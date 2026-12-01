# Лабораторная работа № 6

Вариант 7 — мониторинг дерева подразделов реестра Windows. STUDENT_ID — 068.

## Сборка

В Windows откройте `LR6.sln` в Visual Studio и соберите **Release | ARM64** для UTM на Apple Silicon.
Для обычного ПК есть **Release | x64**. Нужен компонент «Разработка классических приложений на C++».
Проекты настроены на установленный в UTM MSVC v145. При использовании Visual Studio 2022
укажите установленный набор v143 в свойствах обоих проектов.

## Демонстрация

Откройте два PowerShell из корня проекта. В первом создайте учебное дерево и запустите монитор.

```powershell
.\bin\ARM64\Release\writer.exe init 068 demo_key
.\bin\ARM64\Release\monitor.exe key 068 demo_key 20000
```

Дождитесь `READY`. Во втором окне выполните:

```powershell
.\bin\ARM64\Release\writer.exe write 068 demo_key 10 standard 100
```

Через 20 секунд строка `SUMMARY` покажет `total=5`. Для сравнения повторите команды с новым
RUN_ID, например `demo_tree`, и запустите монитор в режиме `tree`: итог `total=10`.
Показатель `events` равен числу принятых сигналов Windows, а `total` — числу различий между
первым и последним снимками. `added`, `modified` и `removed` показывают состав различий.
Режим `key` видит также появление и удаление непосредственных подразделов.

После демонстрации:

```powershell
.\bin\ARM64\Release\writer.exe clean 068 demo_key
.\bin\ARM64\Release\writer.exe clean 068 demo_tree
```

Рабочая область — `HKCU\Software\OSiSP\Lab06\Student_068\Run_<RUN_ID>`.
Переопределить STUDENT_ID, RUN_ID, число операций, профиль, задержку и длительность
можно аргументами командной строки. Подробности доступны через `--help`.

## Эксперименты

В PowerShell из корня проекта:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\tests\run.ps1
```

Скрипт берет по три повтора для 10, 50 и 100 операций в стандартном и индивидуальном
профилях. В каждом повторе он запускает оба монитора для одного дерева. Скрипт автоматически
проверяет итоговые числа и удаляет созданный Run. Параметр `-Out` задает каталог выгрузки.

Команда для дополнительных параметров на защите, например 30 операций:

```powershell
.\tests\run.ps1 -Counts 30 -Profiles individual -Repeats 3 -DelayMs 10 -SkipChecks -Out .\results\defense
```

Если прямой вызов PS1 недоступен, запустите PowerShell с `-ExecutionPolicy Bypass` только
для текущего процесса. Для графиков нужен Python с Pillow:

```powershell
python .\tests\plot_results.py .\results\benchmark.csv .\results\figures
```

В `results` находятся измерения и журналы UTM. В `docs` — отчет с листингами.
