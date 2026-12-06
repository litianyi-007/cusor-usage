#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace gg {

struct Formatting {
    // UTF-8 <-> UTF-16 helpers for Win32 & DirectWrite
    static std::wstring toWide(std::string_view utf8);
    static std::string toUtf8(std::wstring_view wide);
    static std::string trim(std::string_view s);
    static std::string toLower(std::string_view s);
    static std::string capitalize(std::string_view s);

    // Value formatters (parity with macOS Formatting.swift)
    static std::string cents(double centsValue);
    static std::string tokens(uint64_t count);
    static std::string tokensDelta(int64_t delta);
    static double clampPercent(double value);
    static std::string percent1(double value);
    static std::string percent0(double value);
    static std::string credits(double val);

    // Time helpers (Unix epoch seconds UTC)
    static int64_t nowUnixSec();
    static int64_t startOfLocalTodayUnixSec(int64_t nowSec = 0);
    static std::string msDate(const std::optional<std::string>& msStr);
    static std::optional<int> daysUntilMs(const std::optional<std::string>& msStr);
    static std::string localDateYMD(int64_t unixSec);
    static std::string localTimeHMS(int64_t unixSec);
    static std::optional<int64_t> parseISO8601(const std::optional<std::string>& raw);
    static std::optional<std::string> countdown(std::optional<int64_t> targetUnixSec, int64_t nowSec = 0);
    static std::string abbreviateHomePath(const std::string& path);
};

} // namespace gg
