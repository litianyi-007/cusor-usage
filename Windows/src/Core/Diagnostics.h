#pragma once

#include <string>
#include <string_view>

namespace gg {

class Diagnostics {
public:
    static std::wstring logFilePath();
    static void log(std::string_view msg);
    static void diagnose(std::string_view msg);
};

} // namespace gg
