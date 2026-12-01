#include "common.hpp"
#include <map>
#include <set>
#include <vector>

struct Event {
    HANDLE handle = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    Event() {
        if (!handle) check(GetLastError(), L"CreateEventW", L"registry change", L"EVENT_CREATE");
    }
    ~Event() {
        if (!CloseHandle(handle))
            log_error(L"CloseHandle", L"registry change", GetLastError(), L"EVENT_CLOSE");
    }
    Event(const Event&) = delete;
    Event& operator=(const Event&) = delete;
};

struct Value {
    DWORD type = 0;
    std::vector<BYTE> bytes;
    bool operator==(const Value& other) const {
        return type == other.type && bytes == other.bytes;
    }
};

struct Snapshot {
    std::set<std::wstring> keys;
    std::map<std::pair<std::wstring, std::wstring>, Value> values;
};

bool read_key(HKEY handle, const std::wstring& path, bool tree, Snapshot& state) {
    std::vector<wchar_t> name(16384);
    std::vector<BYTE> bytes(256);
    for (DWORD i = 0;;) {
        DWORD chars = static_cast<DWORD>(name.size());
        DWORD size = static_cast<DWORD>(bytes.size());
        DWORD type = 0;
        const LSTATUS status = RegEnumValueW(handle, i, name.data(), &chars,
                                             nullptr, &type, bytes.data(), &size);
        if (status == ERROR_NO_MORE_ITEMS) break;
        if (path != L"." && missing(status)) return false;
        if (status == ERROR_MORE_DATA && size > bytes.size()) {
            bytes.resize(size);
            continue;
        }
        check(status, L"RegEnumValueW", path, L"SNAPSHOT_VALUE");
        state.values[{path, std::wstring(name.data(), chars)}] =
            Value{type, std::vector<BYTE>(bytes.begin(), bytes.begin() + size)};
        ++i;
    }

    for (DWORD i = 0;; ++i) {
        wchar_t child[256];
        DWORD chars = 256;
        const LSTATUS status = RegEnumKeyExW(handle, i, child, &chars, nullptr,
                                            nullptr, nullptr, nullptr);
        if (status == ERROR_NO_MORE_ITEMS) break;
        if (path != L"." && missing(status)) return false;
        check(status, L"RegEnumKeyExW", path, L"SNAPSHOT_SUBKEY");
        const std::wstring child_path = path + L"\\" + std::wstring(child, chars);
        state.keys.insert(child_path);
        if (!tree) continue;

        Key subkey;
        subkey.name = child_path;
        const LSTATUS opened = RegOpenKeyExW(handle, child, 0,
            KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS, &subkey.handle);
        if (missing(opened)) return false;
        check(opened, L"RegOpenKeyExW", child_path, L"SNAPSHOT_OPEN");
        if (!read_key(subkey.handle, child_path, true, state)) return false;
    }
    return true;
}

Snapshot capture(const Key& root, bool tree) {
    for (int attempt = 0; attempt < 4; ++attempt) {
        Snapshot state;
        if (read_key(root.handle, L".", tree, state)) return state;
    }
    check(ERROR_RETRY, L"RegEnumKeyExW/RegOpenKeyExW/RegEnumValueW", root.name, L"SNAPSHOT");
    return {};
}

struct Diff {
    size_t added = 0;
    size_t modified = 0;
    size_t removed = 0;
    size_t total() const { return added + modified + removed; }
};

Diff compare(const Snapshot& before, const Snapshot& after, bool details = false) {
    Diff diff;
    for (const auto& key : after.keys) {
        if (before.keys.count(key)) continue;
        ++diff.added;
        if (details) log(L"FINAL_ADD_KEY", key);
    }
    for (const auto& key : before.keys) {
        if (after.keys.count(key)) continue;
        ++diff.removed;
        if (details) log(L"FINAL_REMOVE_KEY", key);
    }
    for (const auto& [id, value] : after.values) {
        const auto old = before.values.find(id);
        const auto object = id.first + L":" + (id.second.empty() ? L"(Default)" : id.second);
        if (old == before.values.end()) {
            ++diff.added;
            if (details) log(L"FINAL_ADD_VALUE", object);
        } else if (!(old->second == value)) {
            ++diff.modified;
            if (details) log(L"FINAL_MODIFY_VALUE", object);
        }
    }
    for (const auto& [id, value] : before.values) {
        if (after.values.count(id)) continue;
        ++diff.removed;
        if (details) log(L"FINAL_REMOVE_VALUE",
                         id.first + L":" + (id.second.empty() ? L"(Default)" : id.second));
    }
    return diff;
}

int wmain(int argc, wchar_t** argv) {
    console_utf8();
    if (argc == 2 && std::wstring_view(argv[1]) == L"--help") {
        std::wcout << L"monitor key|tree STUDENT_ID RUN_ID [duration-ms (default 15000)]\n";
        return 0;
    }
    try {
        if (argc < 4 || argc > 5) throw std::invalid_argument("Invalid argument count");
        const std::wstring mode = argv[1];
        if (mode != L"key" && mode != L"tree")
            throw std::invalid_argument("Expected key or tree");
        const bool tree = mode == L"tree";
        const std::wstring path = run_path(argv[2], argv[3]);
        const unsigned duration = argc == 5 ? number(argv[4], 20, 600000) : 15000;

        Event event;
        Key root;
        root.open(HKEY_CURRENT_USER, path, KEY_NOTIFY | KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS);
        log(L"REG_OPEN", path, L"OK mode=" + mode);
        const auto arm = [&] {
            check(RegNotifyChangeKeyValue(root.handle, tree,
                  REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET, event.handle, TRUE),
                  L"RegNotifyChangeKeyValue", path, L"NOTIFY_ARM");
        };
        arm();
        const Snapshot initial = capture(root, tree);
        Snapshot previous = initial;
        log(L"READY", path, L"OK mode=" + mode);

        const ULONGLONG deadline = GetTickCount64() + duration;
        size_t events = 0;
        size_t intermediate = 0;
        while (true) {
            const ULONGLONG now = GetTickCount64();
            if (now >= deadline) break;
            const DWORD wait = WaitForSingleObject(event.handle, static_cast<DWORD>(deadline - now));
            if (wait == WAIT_TIMEOUT) break;
            if (wait == WAIT_FAILED)
                check(GetLastError(), L"WaitForSingleObject", path, L"NOTIFY_WAIT");
            if (wait != WAIT_OBJECT_0)
                check(ERROR_INVALID_DATA, L"WaitForSingleObject", path, L"NOTIFY_WAIT");
            ++events;
            arm();
            Snapshot current = capture(root, tree);
            const Diff delta = compare(previous, current);
            intermediate += delta.total();
            previous = std::move(current);
            log(L"NOTIFY", path, L"OK delta=" + std::to_wstring(delta.total()));
        }

        const auto start = counter();
        const Snapshot final = capture(root, tree);
        const Diff diff = compare(initial, final);
        const double ms = elapsed_ms(start, counter());
        compare(initial, final, true);
        std::wcout << L"SUMMARY mode=" << mode << L" events=" << events
                   << L" intermediate=" << intermediate << L" added=" << diff.added
                   << L" modified=" << diff.modified << L" removed=" << diff.removed
                   << L" total=" << diff.total() << L" snapshot_ms="
                   << std::fixed << std::setprecision(6) << ms << std::endl;
        log(L"FINISH", path);
        return 0;
    } catch (const WinError&) {
        return 1;
    } catch (const std::exception& error) {
        return report_argument(error);
    }
}
