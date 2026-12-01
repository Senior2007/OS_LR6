param(
    [string]$Bin = ".\bin\ARM64\Release",
    [string]$Out = ".\results\rerun",
    [ValidatePattern('^\d{3}$')][string]$Student = "068",
    [int[]]$Counts = @(10, 50, 100),
    [ValidateSet('standard', 'individual')][string[]]$Profiles = @('standard', 'individual'),
    [ValidateRange(1, 20)][int]$Repeats = 3,
    [ValidateRange(0, 1000)][int]$DelayMs = 5,
    [switch]$SkipChecks
)
$ErrorActionPreference = 'Stop'
foreach ($count in $Counts) {
    if ($count -lt 1 -or $count -gt 1000) { throw 'Counts must be between 1 and 1000.' }
}
$monitor = (Resolve-Path (Join-Path $Bin 'monitor.exe')).Path
$writer = (Resolve-Path (Join-Path $Bin 'writer.exe')).Path
$Out = (New-Item -ItemType Directory -Force $Out).FullName
$logs = (New-Item -ItemType Directory -Force (Join-Path $Out 'logs')).FullName
$prefix = [guid]::NewGuid().ToString('N').Substring(0, 10)
$rows = @()
$checks = @()

function Read-Log($path) { [IO.File]::ReadAllText($path, [Text.Encoding]::UTF8) }

function Start-Exe($exe, $arguments) {
    $info = New-Object Diagnostics.ProcessStartInfo
    $info.FileName = $exe
    $info.Arguments = $arguments -join ' '
    $info.UseShellExecute = $false
    $info.CreateNoWindow = $true
    $info.RedirectStandardOutput = $true
    $info.StandardOutputEncoding = [Text.Encoding]::UTF8
    [Diagnostics.Process]::Start($info)
}

function Run-Exe($exe, $arguments, $logPath, $expected = 0) {
    $process = Start-Exe $exe $arguments
    try {
        $contents = $process.StandardOutput.ReadToEnd()
        $process.WaitForExit()
        [IO.File]::WriteAllText($logPath, $contents)
        if ($process.ExitCode -ne $expected) {
            throw "$($process.ExitCode) (expected $expected): $contents"
        }
    } finally { $process.Dispose() }
}

function Wait-Ready($process, $mode) {
    $lines = New-Object 'System.Collections.Generic.List[string]'
    $ready = [Diagnostics.Stopwatch]::StartNew()
    do {
        $next = $process.StandardOutput.ReadLineAsync()
        if (!$next.Wait([Math]::Max(0, 3000 - [int]$ready.ElapsedMilliseconds)) -or
            $null -eq $next.Result) {
            throw "Monitor $mode did not reach READY. $($lines -join ' ')"
        }
        $lines.Add($next.Result)
    } until ($next.Result -match '^\[.+?\] READY ')
    ($lines -join "`r`n") + "`r`n"
}

function Check-Equal($label, $actual, $expected) {
    if ($actual -ne $expected) { throw "${label}: got $actual, expected $expected" }
}

function Summary($file) {
    $line = (Read-Log $file) -split '\r?\n' | Where-Object { $_ -match '^SUMMARY ' }
    if (@($line).Count -ne 1) { throw "Expected one SUMMARY in $file" }
    $result = @{}
    foreach ($pair in ($line -split ' ' | Select-Object -Skip 1)) {
        $key, $value = $pair -split '=', 2
        $result[$key] = $value
    }
    $result
}

function Run-Trial($profile, $count, $rep, $delay) {
    $name = "$profile-$count-$rep"
    $run = "$prefix-$name"
    $duration = [Math]::Min(600000, 1500 + $count * ($delay + 16))
    if ($delay -gt 0 -and $count * ($delay + 16) -gt 598500) {
        throw 'This delay and count exceed the 600-second monitoring window.'
    }
    Run-Exe $writer @('init', $Student, $run) (Join-Path $logs "$name-init.log")
    $processes = @{}
    $headers = @{}
    $output = @{}
    try {
        foreach ($mode in @('key', 'tree')) {
            $processes[$mode] = Start-Exe $monitor @($mode, $Student, $run, $duration)
        }
        foreach ($mode in @('key', 'tree')) {
            $headers[$mode] = Wait-Ready $processes[$mode] $mode
            $output[$mode] = $processes[$mode].StandardOutput.ReadToEndAsync()
        }

        $writeLog = Join-Path $logs "$name-writer.log"
        if ($profile -eq 'structure') {
            Run-Exe $writer @('structure', $Student, $run) $writeLog
        } else {
            Run-Exe $writer @('write', $Student, $run, $count, $profile, $delay) $writeLog
        }
        $written = Summary $writeLog
        Check-Equal 'Writer operations' ([int]$written.operations) $count
        if ($profile -ne 'structure') {
            $rootWrites = switch ($profile) {
                'standard' { [Math]::Floor($count / 2) }
                'individual' { [Math]::Floor($count / 5) }
                'child' { 0 }
            }
            Check-Equal 'Writer root' ([int]$written.root) $rootWrites
            Check-Equal 'Writer child' ([int]$written.child) ($count - $rootWrites)
        }
        foreach ($mode in @('key', 'tree')) {
            $process = $processes[$mode]
            $process.WaitForExit()
            $file = Join-Path $logs "$name-$mode.log"
            [IO.File]::WriteAllText($file, $headers[$mode] + $output[$mode].Result)
            Check-Equal "$mode exit" $process.ExitCode 0
            $summary = Summary $file
            Check-Equal 'Mode' $summary.mode $mode
            if ($profile -eq 'structure') {
                $expected = if ($mode -eq 'tree') { 2 } else { 1 }
                Check-Equal "$mode added" ([int]$summary.added) $expected
                Check-Equal "$mode modified" ([int]$summary.modified) $expected
                Check-Equal "$mode removed" ([int]$summary.removed) (2 * $expected)
                Check-Equal "$mode total" ([int]$summary.total) (4 * $expected)
                if ((Read-Log $file) -notmatch 'FINAL_REMOVE_KEY .*Retire') {
                    throw 'Direct subkey removal is missing from the final difference.'
                }
                if ((Read-Log $file) -match 'FINAL_.*Temporary') {
                    throw 'The transient value appeared in the final difference.'
                }
            } else {
                $expected = if ($mode -eq 'tree') { $count } else { $rootWrites }
                Check-Equal "$mode added" ([int]$summary.added) $expected
                Check-Equal "$mode total" ([int]$summary.total) $expected
                Check-Equal "$mode modified" ([int]$summary.modified) 0
                Check-Equal "$mode removed" ([int]$summary.removed) 0
            }
            if ($expected -eq 0) {
                Check-Equal "$mode events" ([int]$summary.events) 0
            } elseif ([int]$summary.events -lt 1) {
                throw "$mode did not receive any notification."
            }
            [pscustomobject]@{
                profile = $profile; count = $count; repeat = $rep; mode = $mode
                delay_ms = $delay; run_id = $run; events = [int]$summary.events
                intermediate = [int]$summary.intermediate; added = [int]$summary.added
                modified = [int]$summary.modified; removed = [int]$summary.removed
                total = [int]$summary.total; snapshot_ms = $summary.snapshot_ms
            }
        }
    } finally {
        foreach ($process in $processes.Values) {
            if (!$process.HasExited) { $process.Kill(); $process.WaitForExit() }
            $process.Dispose()
        }
        Run-Exe $writer @('clean', $Student, $run) (Join-Path $logs "$name-clean.log")
    }
}

foreach ($profile in $Profiles) {
    foreach ($count in $Counts) {
        for ($rep = 1; $rep -le $Repeats; ++$rep) {
            $rows += Run-Trial $profile $count $rep $DelayMs
            Write-Output "PASS $profile $count repeat $rep"
        }
    }
}
$rows | Export-Csv -NoTypeInformation -Encoding UTF8 (Join-Path $Out 'benchmark.csv')

if (!$SkipChecks) {
    $extra = @()
    foreach ($rep in 1..3) {
        $extra += Run-Trial 'child' 10 $rep 5
        $extra += Run-Trial 'structure' 10 $rep 0
        $extra += Run-Trial 'standard' 100 ($rep + 10) 0
    }
    $extra | Export-Csv -NoTypeInformation -Encoding UTF8 (Join-Path $Out 'checks.csv')
    $checks += 'PASS child-only x3: key=0, tree=10 final; key notifications=0'
    $checks += 'PASS structure x3: key=4, tree=8 final; temporary value absent'
    $checks += 'PASS burst x3: key=50, tree=100 final; signals counted separately'
    $file = Join-Path $logs 'missing-monitor.log'
    Run-Exe $monitor @('key', $Student, "missing-$prefix", 200) $file 1
    if ((Read-Log $file) -notmatch 'api=RegOpenKeyExW.*code=2') { throw 'Missing API error' }
    $checks += 'PASS missing section: API name, message and code 2'
    $file = Join-Path $logs 'invalid-writer.log'
    Run-Exe $writer @('init', $Student, 'invalid\Other') $file 2
    if ((Read-Log $file) -notmatch 'ARGUMENTS .*ERROR') { throw 'Missing argument error' }
    $checks += 'PASS invalid RUN_ID rejects a backslash'
    $checks | Set-Content -Encoding UTF8 (Join-Path $Out 'checks.txt')
    $checks
}
