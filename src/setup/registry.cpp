#include "setup/registry.h"
#include "setup/locations.h"

namespace atom::setup {
namespace {

class Key {
public:
    Key(const std::wstring& path, REGSAM access, bool create = false) {
        status_ = create ? RegCreateKeyExW(locations().registry, path.c_str(), 0, nullptr, 0, access, nullptr, &h_, nullptr)
                         : RegOpenKeyExW(locations().registry, path.c_str(), 0, access, &h_);
    }
    ~Key() { if (h_) RegCloseKey(h_); }
    Key(const Key&) = delete;
    Key& operator=(const Key&) = delete;
    explicit operator bool() const { return h_ != nullptr; }
    HKEY get() const { return h_; }
    LSTATUS status() const { return status_; }
private:
    HKEY h_ = nullptr;
    LSTATUS status_;
};

void deleteEmptyKeys(std::wstring path) {
    for (size_t slash; (slash = path.find_last_of(L'\\')) != path.npos; path.resize(slash)) {
        DWORD subkeys = 0, values = 0;
        {
            const Key key(path, KEY_READ);
            if (!key || RegQueryInfoKeyW(key.get(), nullptr, nullptr, nullptr, &subkeys, nullptr, nullptr, &values, nullptr, nullptr, nullptr, nullptr)) return;
        }
        if (subkeys || values || RegDeleteKeyW(locations().registry, path.c_str())) return;
    }
}

}  // namespace

std::optional<std::wstring> readText(const std::wstring& key, const std::wstring& name) {
    const HKEY root = locations().registry;
    DWORD bytes = 0;
    if (RegGetValueW(root, key.c_str(), name.c_str(), RRF_RT_REG_SZ, nullptr, nullptr, &bytes)) return std::nullopt;
    std::wstring text(bytes / sizeof(wchar_t), L'\0');
    if (RegGetValueW(root, key.c_str(), name.c_str(), RRF_RT_REG_SZ, nullptr, text.data(), &bytes)) return std::nullopt;
    text.resize(wcslen(text.c_str()));
    return text;
}

std::optional<DWORD> readNumber(const std::wstring& key, const std::wstring& name) {
    DWORD number = 0, bytes = sizeof number;
    if (RegGetValueW(locations().registry, key.c_str(), name.c_str(), RRF_RT_REG_DWORD, nullptr, &number, &bytes)) return std::nullopt;
    return number;
}

std::vector<std::wstring> valueNames(const std::wstring& path) {
    std::vector<std::wstring> names;
    const Key key(path, KEY_READ);
    if (!key) return names;
    std::vector<wchar_t> name(16'384);                          // the longest name Windows allows
    for (DWORD i = 0, length; length = static_cast<DWORD>(name.size()),
         RegEnumValueW(key.get(), i, name.data(), &length, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS; ++i)
        names.emplace_back(name.data(), length);
    return names;
}

LSTATUS writeValue(const RegistryValue& value, bool& changed) {
    const auto* text = std::get_if<std::wstring>(&value.data);
    const auto* number = std::get_if<DWORD>(&value.data);
    if (text ? readText(value.key, value.name) == *text : readNumber(value.key, value.name) == *number) return ERROR_SUCCESS;
    changed = true;
    const Key key(value.key, KEY_SET_VALUE, true);
    if (!key) return key.status();
    return text ? RegSetValueExW(key.get(), value.name.c_str(), 0, REG_SZ, reinterpret_cast<const BYTE*>(text->c_str()),
                                 static_cast<DWORD>((text->size() + 1) * sizeof(wchar_t)))
                : RegSetValueExW(key.get(), value.name.c_str(), 0, REG_DWORD, reinterpret_cast<const BYTE*>(number), sizeof *number);
}

void deleteValue(const std::wstring& path, const std::wstring& name) {
    if (const Key key(path, KEY_SET_VALUE); key) RegDeleteValueW(key.get(), name.c_str());
    deleteEmptyKeys(path);
}

void deleteTree(const std::wstring& path) {
    if (RegDeleteTreeW(locations().registry, path.c_str()) == ERROR_SUCCESS) deleteEmptyKeys(path.substr(0, path.find_last_of(L'\\')));
}

std::optional<RegistryUndo::RawValue> RegistryUndo::readRaw(const std::wstring& path, const std::wstring& name) {
    const Key key(path, KEY_READ);
    RawValue value{path, name, REG_NONE, {}};
    DWORD bytes = 0;
    if (!key || RegQueryValueExW(key.get(), name.c_str(), nullptr, &value.type, nullptr, &bytes)) return std::nullopt;
    value.data.resize(bytes);
    if (RegQueryValueExW(key.get(), name.c_str(), nullptr, &value.type, value.data.data(), &bytes)) return std::nullopt;
    return value;
}

void RegistryUndo::collect(const std::wstring& path) {
    for (const std::wstring& name : valueNames(path))
        if (auto value = readRaw(path, name)) values_.push_back(std::move(*value));
    std::vector<std::wstring> children;
    if (const Key key(path, KEY_READ); key) {
        wchar_t name[256];
        for (DWORD i = 0, length; length = ARRAYSIZE(name),
             RegEnumKeyExW(key.get(), i, name, &length, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS; ++i)
            children.emplace_back(name, length);
    }
    for (const std::wstring& child : children) collect(path + L'\\' + child);
}

void RegistryUndo::rememberTree(const std::wstring& key) {
    trees_.push_back(key);
    collect(key);
}

void RegistryUndo::rememberValue(const std::wstring& key, const std::wstring& name) {
    if (auto value = readRaw(key, name)) values_.push_back(std::move(*value));
    else missing_.emplace_back(key, name);
}

RegistryUndo::~RegistryUndo() {
    if (keep_) return;
    for (const std::wstring& tree : trees_) deleteTree(tree);
    for (const auto& [key, name] : missing_) deleteValue(key, name);
    for (const RawValue& value : values_)
        if (const Key key(value.key, KEY_SET_VALUE, true); key)
            RegSetValueExW(key.get(), value.name.c_str(), 0, value.type, value.data.data(), static_cast<DWORD>(value.data.size()));
}

}  // namespace atom::setup
