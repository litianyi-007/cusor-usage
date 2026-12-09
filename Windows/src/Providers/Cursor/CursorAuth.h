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
    bool encryptedLocalStorage = false;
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
    bool encryptedLocalStorage = false;
};

/// Cursor auth resolver: Windows CredMan -> DPAPI config -> read-only state.vscdb.
/// Newer clients store accessToken as cursor-safe-storage:vN:<base64>. The payload is
/// Chromium os_crypt "v10" AES-GCM; the key is DPAPI-wrapped in Cursor's Local State.
class CursorAuth {
public:
    explicit CursorAuth(const ConfigStore& store) : store_(store) {}

    std::optional<LocalCursorAuth> readLocalAuth() const;
    ResolvedCursorToken resolveToken() const;

private:
    const ConfigStore& store_;
};

} // namespace gg
