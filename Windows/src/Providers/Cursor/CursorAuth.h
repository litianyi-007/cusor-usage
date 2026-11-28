#pragma once

#include "Core/ConfigStore.h"

#include <optional>
#include <string>

namespace gg {

struct LocalCursorAuth {
    std::optional<std::string> accessToken;
    std::optional<std::string> refreshToken;
    std::optional<std::string> email;
    std::optional<std::string> membershipType;
};

enum class CursorTokenSource {
    Manual,
    Auto,
    None
};

std::string cursorTokenSourceText(CursorTokenSource src);

struct ResolvedCursorToken {
    std::optional<std::string> token;
    CursorTokenSource source = CursorTokenSource::None;
    std::optional<std::string> email;
    std::optional<std::string> membership;
};

/// Cursor auth resolver: Windows CredMan -> DPAPI config -> Read-only Cursor state.vscdb
class CursorAuth {
public:
    explicit CursorAuth(const ConfigStore& store) : store_(store) {}

    std::optional<LocalCursorAuth> readLocalAuth() const;
    ResolvedCursorToken resolveToken() const;

private:
    const ConfigStore& store_;
};

} // namespace gg
