#include "app/name_filter.h"

#include <windows.h>

#include <algorithm>
#include <cwctype>

namespace atom {

NameFilter::NameFilter(std::wstring_view query) {
    std::wstring text(query);
    CharLowerBuffW(text.data(), static_cast<DWORD>(text.size()));
    for (size_t at = 0; at < text.size();) {
        const size_t begin = std::find_if_not(text.begin() + at, text.end(), std::iswspace) - text.begin();
        at = std::find_if(text.begin() + begin, text.end(), std::iswspace) - text.begin();
        if (begin < at) words_.push_back(text.substr(begin, at - begin));
    }
}

bool NameFilter::matches(std::wstring_view name) {
    lowered_ = name;
    CharLowerBuffW(lowered_.data(), static_cast<DWORD>(lowered_.size()));
    return std::ranges::all_of(words_, [this](const std::wstring& word) { return lowered_.find(word) != std::wstring::npos; });
}

}  // namespace atom
