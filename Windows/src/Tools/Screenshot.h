#pragma once

#include <string>

namespace gg {

class Screenshot {
public:
    /// Render high-DPI 2x PNG showcases using live machine data into outDir
    static int run(const std::wstring& outDir);
};

} // namespace gg
