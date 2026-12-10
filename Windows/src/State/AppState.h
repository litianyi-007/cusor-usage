#pragma once

#include "Core/ConfigStore.h"
#include "Core/UsageModels.h"
#include "Providers/Antigravity/AntigravityProvider.h"
#include "Providers/Codex/CodexProvider.h"
#include "Providers/Cursor/CursorProvider.h"

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>

namespace gg {

constexpr UINT WM_APP_STATE_UPDATED = WM_APP + 101;
constexpr UINT WM_APP_TOKEN_PULSE   = WM_APP + 102;
constexpr UINT WM_APP_TRAY_CALLBACK = WM_APP + 103;
constexpr UINT WM_APP_SETTINGS_CHANGED = WM_APP + 104;
constexpr UINT WM_APP_RESTORE_HUD   = WM_APP + 105;

/// Immutable UI snapshot taken under lock for tear-free GPU rendering.
struct UiSnapshot {
    AppSettings settings;
    PanelTab activeTab = PanelTab::Overview;

    LoadPhase cursorPhase;
    std::optional<CursorSnapshot> cursor;
    std::string cursorTokenSource = "未配置";

    LoadPhase antigravityPhase;
    std::optional<AntigravityQuotaSnapshot> agQuota;
    std::optional<AntigravityCreditsInfo> agCredits;
    std::optional<AntigravityLocalHistorySnapshot> agHistory;
    std::optional<std::string> resolvedAgyPath;

    LoadPhase codexPhase;
    std::optional<CodexSnapshot> codex;
    std::optional<CodexLocalHistorySnapshot> codexHistory;
    std::optional<std::string> resolvedCodexAuthPath;

    int64_t lastUpdatedUnix = 0;
    int64_t lastTokenDelta = 0;
    uint64_t lastTokenPulseSeq = 0;

    bool isAnyLoading() const { return cursorPhase.isLoading() || antigravityPhase.isLoading() || codexPhase.isLoading(); }
    std::string headerSubtitle() const;
    std::string compactStatusSummary() const;
    std::wstring trayTooltip() const;
    int trayBadgeStatus() const;
    /// Today tokens included by the current display mode. Both and TokensOnly count all three sources.
    uint64_t countedTodayTokens() const;
};

class AppState {
public:
    AppState();
    ~AppState();

    void setNotifyWindow(HWND hwnd);

    UiSnapshot snapshot() const;
    AppSettings settings() const;

    void setActiveTab(PanelTab tab);
    void updateSettings(const AppSettings& next, bool persist = true);
    void saveWindowPosition(int x, int y);

    // Async background refreshes (cache-first, non-blocking)
    void refreshAll();
    void refreshCursorAsync();
    void refreshAntigravityAsync();
    void refreshCodexAsync();
    void refreshLocalTokensFastAsync();

    // Blocking concurrent load for --screenshot / --selfcheck
    void loadAllBlocking();

    // Settings actions
    std::string saveManualCursorToken(const std::string& token);
    std::string clearManualCursorToken();
    std::string saveCustomAgyPath(const std::string& path);
    std::string resetCustomAgyPath();
    std::string saveCustomCodexPath(const std::string& path);
    std::string resetCustomCodexPath();

    const ConfigStore& store() const { return store_; }
    bool hasActiveWorkers() const { return activeWorkers_.load() > 0; }
    void beginShutdown() {
        shuttingDown_.store(true);
        notifyHwnd_.store(nullptr);
    }

private:
    ConfigStore store_;
    CursorProvider cursorProvider_;
    AntigravityProvider antigravityProvider_;
    CodexProvider codexProvider_;

    mutable std::mutex mutex_;
    AppSettings settings_;
    PanelTab activeTab_ = PanelTab::Overview;

    LoadPhase cursorPhase_ = LoadPhase::Idle();
    std::optional<CursorSnapshot> cursor_;
    std::string cursorTokenSource_ = "未配置";

    LoadPhase agPhase_ = LoadPhase::Idle();
    std::optional<AntigravityQuotaSnapshot> agQuota_;
    std::optional<AntigravityCreditsInfo> agCredits_;
    std::optional<AntigravityLocalHistorySnapshot> agHistory_;
    std::optional<std::string> resolvedAgyPath_;

    LoadPhase codexPhase_ = LoadPhase::Idle();
    std::optional<CodexSnapshot> codex_;
    std::optional<CodexLocalHistorySnapshot> codexHistory_;
    std::optional<std::string> resolvedCodexAuthPath_;

    // Non-reversible account fingerprints to invalidate stale secondary fields on account switch
    std::string lastCursorAccountFp_;
    std::string lastCodexAccountFp_;

    int64_t lastUpdatedUnix_ = 0;
    std::optional<uint64_t> prevTodayTokens_;
    int64_t lastTokenDelta_ = 0;
    uint64_t tokenPulseSeq_ = 0;

    std::atomic<HWND> notifyHwnd_{nullptr};
    std::atomic<bool> shuttingDown_{false};
    std::atomic<bool> fetchingCursor_{false};
    std::atomic<bool> fetchingAg_{false};
    std::atomic<bool> fetchingCodex_{false};
    std::atomic<bool> scanningLocal_{false};
    std::atomic<int> activeWorkers_{0};

    void postNotify(UINT msg) const;
    void runCursorFetch(bool waitSecondary);
    void runAntigravityFetch(bool waitCredits);
    void runCodexFetch();
    void runLocalHistoryScan();
};

} // namespace gg
