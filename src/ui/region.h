// What has to be painted again: two places at most, so that a line at the top and one at the foot do not bring everything between them.
#pragma once
#include <windows.h>

namespace ui {

struct Region {
    RECT parts[2]{};
    bool empty() const { return IsRectEmpty(&parts[0]) && IsRectEmpty(&parts[1]); }
    // Of three places, the two become one that waste the least.
    void add(RECT third) {
        if (IsRectEmpty(&third)) return;
        RECT &a = parts[0], &b = parts[1];
        const long long ab = waste(a, b), a3 = waste(a, third), b3 = waste(b, third);
        if (ab < a3 && ab < b3) join(a, b), b = third;
        else join(a3 <= b3 ? a : b, third);
        if (waste(a, b) <= 0) join(a, b), b = {};
    }
    void add(const Region& other) { for (const RECT& r : other.parts) add(r); }
    void moveAndClip(LONG dx, LONG dy, const RECT& to) {
        for (RECT& r : parts) {
            OffsetRect(&r, dx, dy);
            IntersectRect(&r, &r, &to);
        }
    }
private:
    static long long area(const RECT& r) { return static_cast<long long>(r.right - r.left) * (r.bottom - r.top); }
    static void join(RECT& to, const RECT& r) { UnionRect(&to, &to, &r); }
    static long long waste(RECT a, const RECT& b) {     // px painted for nothing; below zero where they overlap
        const long long apart = area(a) + area(b);
        join(a, b);
        return area(a) - apart;
    }
};

}  // namespace ui
