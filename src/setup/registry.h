// Per-user registry entries, below the root in locations(). Key paths start at "Software".
#pragma once
#include <windows.h>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace atom::setup {

struct RegistryValue { std::wstring key, name; std::variant<std::wstring, DWORD> data; };   // name "" = default value

std::optional<std::wstring> readText(const std::wstring& key, const std::wstring& name);
std::optional<DWORD> readNumber(const std::wstring& key, const std::wstring& name);
std::vector<std::wstring> valueNames(const std::wstring& key);
LSTATUS writeValue(const RegistryValue&, bool& changed);       // leaves an equal value alone
void deleteValue(const std::wstring& key, const std::wstring& name);     // both also remove the keys above that are empty now
void deleteTree(const std::wstring& key);

// Remembers entries before they change and puts them back unless keep() is called.
class RegistryUndo {
public:
    RegistryUndo() = default;
    ~RegistryUndo();
    RegistryUndo(const RegistryUndo&) = delete;
    RegistryUndo& operator=(const RegistryUndo&) = delete;
    void rememberTree(const std::wstring& key);
    void rememberValue(const std::wstring& key, const std::wstring& name);
    void keep() { keep_ = true; }
private:
    struct RawValue { std::wstring key, name; DWORD type = REG_NONE; std::vector<BYTE> data; };
    void collect(const std::wstring& key);
    static std::optional<RawValue> readRaw(const std::wstring& key, const std::wstring& name);
    std::vector<std::wstring> trees_;
    std::vector<std::pair<std::wstring, std::wstring>> missing_;   // values that did not exist
    std::vector<RawValue> values_;
    bool keep_ = false;
};

}  // namespace atom::setup
