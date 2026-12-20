// The search field's rule: every typed word must appear somewhere in the name. Any order, any case.
#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace atom {
class NameFilter {
public:
    explicit NameFilter(std::wstring_view query);
    bool empty() const { return words_.empty(); }       // lets everything through
    bool matches(std::wstring_view name);
private:
    std::vector<std::wstring> words_;
    std::wstring lowered_;                               // reused, so that long lists need no memory per name
};
}  // namespace atom
