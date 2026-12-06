#include "Core/Formatting.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>

namespace gg {

std::wstring Formatting::toWide(std::string_view utf8) {
    if (utf8.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), needed);
    return out;
}

std::string Formatting::toUtf8(std::wstring_view wide) {
    if (wide.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

std::string Formatting::trim(std::string_view s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return std::string(s.substr(start, end - start));
}

std::string Formatting::toLower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

std::string Formatting::capitalize(std::string_view s) {
    if (s.empty()) return {};
    std::string out = toLower(s);
    out[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[0])));
    return out;
}

std::string Formatting::cents(double v) {
    if (!std::isfinite(v)) v = 0.0;
    char buf[64];
    std::snprintf(buf, sizeof(buf), "$%.2f", v / 100.0);
    return buf;
}

std::string Formatting::tokens(uint64_t count) {
    char buf[64];
    if (count >= 1'000'000'000ULL) {
        std::snprintf(buf, sizeof(buf), "%.2fB", static_cast<double>(count) / 1e9);
        return buf;
    }
    if (count >= 10'000'000ULL) {
        std::snprintf(buf, sizeof(buf), "%.1fM", static_cast<double>(count) / 1e6);
        return buf;
    }
    if (count >= 1'000'000ULL) {
        std::snprintf(buf, sizeof(buf), "%.2fM", static_cast<double>(count) / 1e6);
        return buf;
    }
    if (count >= 100'000ULL) {
        std::snprintf(buf, sizeof(buf), "%.0fK", static_cast<double>(count) / 1e3);
        return buf;
    }
    if (count >= 1'000ULL) {
        std::snprintf(buf, sizeof(buf), "%.1fK", static_cast<double>(count) / 1e3);
        return buf;
    }
    return std::to_string(count);
}

std::string Formatting::tokensDelta(int64_t delta) {
    if (delta <= 0) return "";
    return "+" + tokens(static_cast<uint64_t>(delta));
}

double Formatting::clampPercent(double value) {
    if (!std::isfinite(value)) return 0.0;
    return std::clamp(value, 0.0, 100.0);
}

std::string Formatting::percent1(double value) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f%%", clampPercent(value));
    return buf;
}

std::string Formatting::percent0(double value) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.0f%%", clampPercent(value));
    return buf;
}

std::string Formatting::credits(double val) {
    if (!std::isfinite(val)) val = 0.0;
    char buf[32];
    if (std::abs(val - std::round(val)) < 0.001) {
        std::snprintf(buf, sizeof(buf), "%.0f", val);
    } else {
        std::snprintf(buf, sizeof(buf), "%.1f", val);
    }
    return buf;
}

int64_t Formatting::nowUnixSec() {
    return static_cast<int64_t>(std::time(nullptr));
}

int64_t Formatting::startOfLocalTodayUnixSec(int64_t nowSec) {
    if (nowSec <= 0) nowSec = nowUnixSec();
    time_t t = static_cast<time_t>(nowSec);
    struct tm localTm {};
    localtime_s(&localTm, &t);
    localTm.tm_hour = 0;
    localTm.tm_min = 0;
    localTm.tm_sec = 0;
    return static_cast<int64_t>(std::mktime(&localTm));
}

std::string Formatting::msDate(const std::optional<std::string>& msStr) {
    if (!msStr || msStr->empty()) return "—";
    char* endPtr = nullptr;
    double ms = std::strtod(msStr->c_str(), &endPtr);
    if (!endPtr || ms <= 0.0) return "—";
    time_t t = static_cast<time_t>(ms / 1000.0);
    struct tm localTm {};
    if (localtime_s(&localTm, &t) != 0) return "—";
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d",
                  localTm.tm_year + 1900, localTm.tm_mon + 1, localTm.tm_mday);
    return buf;
}

std::optional<int> Formatting::daysUntilMs(const std::optional<std::string>& msStr) {
    if (!msStr || msStr->empty()) return std::nullopt;
    char* endPtr = nullptr;
    double ms = std::strtod(msStr->c_str(), &endPtr);
    if (!endPtr || ms <= 0.0) return std::nullopt;
    double days = (ms / 1000.0 - static_cast<double>(nowUnixSec())) / 86400.0;
    return std::max(0, static_cast<int>(std::llround(days)));
}

std::string Formatting::localDateYMD(int64_t unixSec) {
    if (unixSec <= 946'684'800LL) return "—";
    time_t t = static_cast<time_t>(unixSec);
    struct tm localTm {};
    if (localtime_s(&localTm, &t) != 0) return "—";
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d",
                  localTm.tm_year + 1900, localTm.tm_mon + 1, localTm.tm_mday);
    return buf;
}

std::string Formatting::localTimeHMS(int64_t unixSec) {
    time_t t = static_cast<time_t>(unixSec);
    struct tm localTm {};
    if (localtime_s(&localTm, &t) != 0) return "--:--:--";
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d",
                  localTm.tm_hour, localTm.tm_min, localTm.tm_sec);
    return buf;
}

std::optional<int64_t> Formatting::parseISO8601(const std::optional<std::string>& raw) {
    if (!raw) return std::nullopt;
    std::string s = trim(*raw);
    if (s.empty()) return std::nullopt;

    // Numeric epoch fallback
    bool allNum = true;
    for (char c : s) {
        if (!std::isdigit(static_cast<unsigned char>(c)) && c != '.') {
            allNum = false;
            break;
        }
    }
    if (allNum) {
        double ep = std::strtod(s.c_str(), nullptr);
        if (ep > 946'684'800.0) return static_cast<int64_t>(ep);
        return std::nullopt;
    }

    int year = 0, mon = 0, day = 0, hour = 0, min = 0, sec = 0;
    int parsed = sscanf_s(s.c_str(), "%d-%d-%dT%d:%d:%d", &year, &mon, &day, &hour, &min, &sec);
    if (parsed < 6) return std::nullopt;

    // Parse timezone offset if present (+HH:MM / -HH:MM / Z)
    int tzOffsetSec = 0;
    size_t tPos = s.find('T');
    if (tPos != std::string::npos) {
        size_t zPos = s.find_first_of("Zz+-", tPos + 1);
        if (zPos != std::string::npos && (s[zPos] == '+' || s[zPos] == '-')) {
            int sign = (s[zPos] == '+') ? 1 : -1;
            int tzh = 0, tzm = 0;
            if (sscanf_s(s.c_str() + zPos + 1, "%d:%d", &tzh, &tzm) >= 1) {
                tzOffsetSec = sign * (tzh * 3600 + tzm * 60);
            }
        }
    }

    struct tm utcTm {};
    utcTm.tm_year = year - 1900;
    utcTm.tm_mon = mon - 1;
    utcTm.tm_mday = day;
    utcTm.tm_hour = hour;
    utcTm.tm_min = min;
    utcTm.tm_sec = sec;

    int64_t epoch = static_cast<int64_t>(_mkgmtime(&utcTm)) - tzOffsetSec;
    // Filter sentinel dates before 2000-01-01 (e.g. 1970-01-01T00:00:00Z)
    if (epoch <= 946'684'800LL) return std::nullopt;
    return epoch;
}

std::optional<std::string> Formatting::countdown(std::optional<int64_t> targetUnixSec, int64_t nowSec) {
    if (!targetUnixSec) return std::nullopt;
    if (nowSec <= 0) nowSec = nowUnixSec();
    int64_t diff = *targetUnixSec - nowSec;
    if (diff <= 0) return std::string("即将重置");

    int64_t days = diff / 86400;
    int64_t hours = (diff % 86400) / 3600;
    int64_t mins = (diff % 3600) / 60;
    if (days > 0) {
        if (hours > 0) return std::to_string(days) + "天" + std::to_string(hours) + "小时";
        return std::to_string(days) + "天";
    }
    if (hours > 0) {
        if (mins > 0) return std::to_string(hours) + "小时" + std::to_string(mins) + "分";
        return std::to_string(hours) + "小时";
    }
    return std::to_string(std::max<int64_t>(1, mins)) + "分钟";
}

std::string Formatting::abbreviateHomePath(const std::string& path) {
    wchar_t buf[MAX_PATH]{};
    DWORD len = GetEnvironmentVariableW(L"USERPROFILE", buf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        std::string home = toUtf8(std::wstring_view(buf, len));
        if (path.size() >= home.size() &&
            _strnicmp(path.c_str(), home.c_str(), home.size()) == 0) {
            return "~" + path.substr(home.size());
        }
    }
    return path;
}

} // namespace gg
