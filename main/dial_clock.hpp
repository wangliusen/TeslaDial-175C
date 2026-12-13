#pragma once
#include <algorithm>
#include <cstdint>

namespace dial {
struct Calendar {
    int year = 2026, month = 1, day = 1, hour = 0, minute = 0;
    static int days(int year, int month) {
        constexpr int n[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        return n[month - 1] + (month == 2 && year % 4 == 0);
    }
    void step(int field, int delta) {
        auto cycle = [delta](int value, int first, int count) {
            return first + (value - first + count + delta) % count;
        };
        switch (field) {
        case 0:
            year = cycle(year, 2020, 80);
            break;
        case 1:
            month = cycle(month, 1, 12);
            break;
        case 2:
            day = cycle(day, 1, days(year, month));
            break;
        case 3:
            hour = cycle(hour, 0, 24);
            break;
        case 4:
            minute = cycle(minute, 0, 60);
            break;
        }
        day = std::min(day, days(year, month));
    }
    int64_t localMinutes() const {
        int n = day - 1;
        for (int y = 2020; y < year; ++y)
            n += 365 + (y % 4 == 0);
        for (int m = 1; m < month; ++m)
            n += days(year, m);
        return n * 1440LL + hour * 60 + minute;
    }
    static Calendar fromMinutes(int64_t t) {
        Calendar c{2020, 1, 1, int(t / 60 % 24), int(t % 60)};
        int n = int(t / 1440);
        while (n >= 365 + (c.year % 4 == 0) && c.year < 2099) {
            n -= 365 + (c.year % 4 == 0);
            ++c.year;
        }
        while (n >= days(c.year, c.month) && c.month < 12) {
            n -= days(c.year, c.month);
            ++c.month;
        }
        c.day = n + 1;
        return c;
    }
};

// Independent display clock. Never change the time used by the radio or authentication.
struct DialClock {
    static constexpr int choices[] = {1, 3, 5, 10, 15, 30};
    int timeout = 5;
    int64_t offset = 0, autoOffset = 0, source = 0;
    bool manual = false;
    void setTimeout(int minutes) {
        for (int v : choices)
            if (minutes == v)
                timeout = v;
    }
    void sync(int64_t utc, int64_t now) {
        if (utc < 1577836800 || utc >= 4102416000LL || source == utc)
            return;
        source = utc;
        autoOffset = (utc - 1577836800 + 8 * 3600) * 1000 - now;
        if (!manual)
            offset = autoOffset;
    }
    void adjust(Calendar date, int64_t now) {
        manual = true;
        offset = date.localMinutes() * 60000 - now;
    }
    int64_t minutes(int64_t now) const {
        const auto value = (offset + now) / 60000;
        return (manual || source) && value >= 0 && value < 29220LL * 1440 ? value : -1;
    }
};
} // namespace dial
