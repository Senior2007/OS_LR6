#include "common.hpp"
#include <random>

constexpr REGSAM edit = KEY_SET_VALUE | KEY_CREATE_SUB_KEY;

void put(const Key& key, const std::wstring& name, DWORD data) {
    const auto object = key.name + L":" + name;
    check(RegSetValueExW(key.handle, name.c_str(), 0, REG_DWORD,
                        reinterpret_cast<const BYTE*>(&data), sizeof(data)),
          L"RegSetValueExW", object, L"REG_SET");
    log(L"REG_SET", object, L"OK data=" + std::to_wstring(data));
}

void erase(const Key& key, const wchar_t* name) {
    check(RegDeleteValueW(key.handle, name), L"RegDeleteValueW",
          key.name + L":" + name, L"REG_DELETE_VALUE");
    log(L"REG_DELETE_VALUE", key.name + L":" + name);
}

void setup(const std::wstring& path) {
    Key root, group, deep, retire, obsolete;
    if (root.create(HKEY_CURRENT_USER, path, edit) != REG_CREATED_NEW_KEY)
        check(ERROR_ALREADY_EXISTS, L"RegCreateKeyExW", path, L"INIT");
    group.create(root.handle, L"GroupA", edit);
    deep.create(group.handle, L"Level2", edit);
    retire.create(root.handle, L"Retire", edit);
    obsolete.create(group.handle, L"Obsolete", edit);
    put(root, L"Base", 1);
    put(root, L"Drop", 2);
    put(deep, L"Base", 3);
    put(deep, L"Drop", 4);
    log(L"INIT", path);
}

void erase_key(const Key& parent, const wchar_t* name) {
    const auto object = parent.name + L"\\" + name;
    check(RegDeleteKeyW(parent.handle, name), L"RegDeleteKeyW", object, L"REG_DELETE_KEY");
    log(L"REG_DELETE_KEY", object);
}

void structural_changes(const std::wstring& path) {
    Key root, group, deep, direct, nested;
    root.open(HKEY_CURRENT_USER, path, edit);
    group.open(root.handle, L"GroupA", edit);
    deep.open(group.handle, L"Level2", edit);
    direct.create(root.handle, L"DirectNew", edit);
    nested.create(group.handle, L"NestedNew", edit);
    log(L"REG_CREATE", path + L"\\DirectNew");
    log(L"REG_CREATE", path + L"\\GroupA\\NestedNew");
    put(root, L"Base", 11);
    put(deep, L"Base", 13);
    erase(root, L"Drop");
    erase(deep, L"Drop");
    erase_key(root, L"Retire");
    erase_key(group, L"Obsolete");
    put(deep, L"Temporary", 42);
    erase(deep, L"Temporary");
    std::wcout << L"SUMMARY profile=structure operations=10\n";
}

void write_values(const std::wstring& path, unsigned count, const std::wstring& profile,
                  unsigned delay, unsigned seed) {
    Key root, group, deep;
    root.open(HKEY_CURRENT_USER, path, edit);
    group.open(root.handle, L"GroupA", edit);
    deep.open(group.handle, L"Level2", edit);
    std::mt19937 rng(seed);
    unsigned root_writes = 0;
    for (unsigned i = 1; i <= count; ++i) {
        const bool at_root = profile == L"standard" ? i % 2 == 0
                          : profile == L"individual" && i % 5 == 0;
        const Key& target = at_root ? root
                          : profile == L"individual" && rng() % 2 == 0 ? group : deep;
        const DWORD data = profile == L"individual" ? rng() : i;
        put(target, L"Item_" + std::to_wstring(i), data);
        root_writes += at_root;
        if (delay && i < count) Sleep(delay);
    }
    std::wcout << L"SUMMARY profile=" << profile << L" operations=" << count
               << L" root=" << root_writes << L" child=" << count - root_writes
               << L" seed=" << seed << std::endl;
}

int wmain(int argc, wchar_t** argv) {
    console_utf8();
    if (argc == 2 && std::wstring_view(argv[1]) == L"--help") {
        std::wcout << L"writer init|clean|structure STUDENT_ID RUN_ID\n"
                   << L"writer write STUDENT_ID RUN_ID COUNT [standard|individual|child] [delay-ms]\n";
        return 0;
    }
    try {
        if (argc < 4) throw std::invalid_argument("Invalid argument count");
        const std::wstring action = argv[1];
        const std::wstring path = run_path(argv[2], argv[3]);
        if (action == L"write" && argc >= 5 && argc <= 7) {
            const auto count = number(argv[4], 1, 1000);
            const std::wstring profile = argc >= 6 ? argv[5] : L"standard";
            if (profile != L"standard" && profile != L"individual" && profile != L"child")
                throw std::invalid_argument("Unknown profile");
            const auto delay = argc == 7 ? number(argv[6], 0, 1000) : 5;
            const auto seed = 1000 + number(argv[2], 0, 999) * 97;
            write_values(path, count, profile, delay, seed);
        } else if (action == L"init" && argc == 4) {
            setup(path);
        } else if (action == L"structure" && argc == 4) {
            structural_changes(path);
        } else if (action == L"clean" && argc == 4) {
            check(RegDeleteTreeW(HKEY_CURRENT_USER, path.c_str()),
                  L"RegDeleteTreeW", path, L"REG_CLEAN");
            log(L"REG_CLEAN", path);
        } else {
            throw std::invalid_argument("Unknown action or invalid argument count");
        }
        return 0;
    } catch (const WinError&) {
        return 1;
    } catch (const std::exception& error) {
        return report_argument(error);
    }
}
