#include "State/AppState.h"
#include "Core/Diagnostics.h"
#include "Core/Formatting.h"

#include <algorithm>
#include <chrono>
#include <functional>
#include <thread>

namespace gg {

namespace {
/// Non-reversible lightweight fingerprint for detecting account/token switches without retaining raw secrets.
std::string accountFingerprint(const std::string& a, const std::string& b = {}) {
    size_t h1 = std::hash<std::string>{}(a);
    size_t h2 = std::hash<std::string>{}(b);
    return std::to_string(h1) + ":" + std::to_string(a.size()) + ":" + std::to_string(h2);
}
} // namespace

std::string UiSnapshot::headerSubtitle() const {
    std::string grok = "Grok";
    if (cursor) {
        if (cursor->planName && !cursor->planName->empty()) {
            grok = "Grok " + *cursor->planName;
        } else if (cursor->membership && !cursor->membership->empty()) {
            grok = "Grok " + Formatting::capitalize(*cursor->membership);
        }
    }
    std::string gpt;
    if (codex) {
        gpt = "GPT " + codex->planDisplayName();
    } else if (resolvedCodexAuthPath) {
        gpt = "GPT";
    }

    const AgentOrder order = normalizedAgentOrder(settings.agentOrder);
    std::string out;
    auto append = [&](const std::string& part) {
        if (part.empty()) return;
        if (!out.empty()) out += " · ";
        out += part;
    };
    for (AgentId id : order.ids) {
        switch (id) {
            case AgentId::Grok: append(grok); break;
            case AgentId::Gemini: append("Antigravity 2.0"); break;
            case AgentId::Gpt: append(gpt); break;
        }
    }
    return out;
}

std::string UiSnapshot::compactStatusSummary() const {
    auto cText = cursor ? cursor->compactPercentTitle() : std::nullopt;
    auto aText = agQuota ? agQuota->compactPercentTitle() : std::nullopt;
    auto gText = codex ? codex->compactRemainingTitle() : std::nullopt;

    switch (settings.displayMode) {
        case HudDisplayMode::CursorOnly:
            return cText ? ("Grok " + *cText) : "Grok --";
        case HudDisplayMode::AntigravityOnly:
            return aText ? ("Gemini " + *aText) : "Gemini --";
        case HudDisplayMode::GptOnly:
            return gText ? ("GPT " + *gText) : "GPT --";
        case HudDisplayMode::TokensOnly: {
            uint64_t today = countedTodayTokens();
            return today > 0 ? ("今日 " + Formatting::tokens(today)) : "Token 0";
        }
        case HudDisplayMode::Both:
        default: {
            std::string out;
            const AgentOrder order = normalizedAgentOrder(settings.agentOrder);
            for (AgentId id : order.ids) {
                std::optional<std::string> text;
                const char* name = agentDisplayName(id);
                switch (id) {
                    case AgentId::Grok: text = cText; break;
                    case AgentId::Gemini: text = aText; break;
                    case AgentId::Gpt: text = gText; break;
                }
                if (!text) continue;
                if (!out.empty()) out += " · ";
                out += std::string(name) + " " + *text;
            }
            return out.empty() ? "GGUsage" : out;
        }
    }
}

std::wstring UiSnapshot::trayTooltip() const {
    std::string tip = "GGUsage";
    const AgentOrder order = normalizedAgentOrder(settings.agentOrder);
    for (AgentId id : order.ids) {
        switch (id) {
            case AgentId::Grok:
                if (cursor) {
                    if (auto c = cursor->compactPercentTitle()) {
                        tip += "\nGrok: " + *c;
                    }
                }
                break;
            case AgentId::Gemini:
                if (agQuota) {
                    if (auto a = agQuota->compactPercentTitle()) {
                        tip += "\nGemini (5h/周): " + *a;
                    }
                }
                break;
            case AgentId::Gpt:
                if (codex) {
                    if (auto g = codex->compactRemainingTitle()) {
                        tip += "\nGPT 余额: " + *g;
                        if (codex->credits.unlimited) tip += " · Credits 无限";
                        else if (codex->credits.hasCredits) tip += " · $" + codex->credits.balance;
                        else if (codex->credits.resetCreditsAvailable > 0) tip += " · 重置×" + std::to_string(codex->credits.resetCreditsAvailable);
                    }
                }
                break;
        }
    }
    if ((cursor && cursor->todayTokens) || agHistory || codexHistory) {
        tip += "\n今日 Token: " + Formatting::tokens(countedTodayTokens());
    }
    // NOTIFYICONDATAW szTip max is 127 chars + null
    std::wstring w = Formatting::toWide(tip);
    if (w.size() > 125) w.resize(125);
    return w;
}

uint64_t UiSnapshot::countedTodayTokens() const {
    uint64_t total = 0;
    if (countGrokToday(settings.displayMode) && cursor && cursor->todayTokens) {
        total += *cursor->todayTokens;
    }
    if (countAntigravityToday(settings.displayMode) && agHistory) {
        total += agHistory->today(settings.includeCliTokens).totalTokens();
    }
    if (countGptToday(settings.displayMode) && codexHistory) {
        total += codexHistory->todayTokens;
    }
    return total;
}

int UiSnapshot::trayBadgeStatus() const {
    if (isAnyLoading()) return 3;
    double maxPct = 0.0;
    if (cursor) {
        maxPct = std::max(maxPct, cursor->autoPercent().value_or(0.0));
    }
    if (agQuota) {
        maxPct = std::max(maxPct, agQuota->geminiFiveHourUsed().value_or(0.0));
        maxPct = std::max(maxPct, agQuota->geminiWeeklyUsed().value_or(0.0));
    }
    if (codex) {
        maxPct = std::max(maxPct, codex->highestUsedPercent().value_or(0.0));
    }
    if (maxPct >= 85.0) return 2;
    if (maxPct >= 60.0) return 1;
    return 0;
}

AppState::AppState()
    : cursorProvider_(store_),
      antigravityProvider_(store_),
      codexProvider_(store_) {
    settings_ = store_.loadSettings();
    resolvedAgyPath_ = antigravityProvider_.resolvedCLIPath(settings_.customAgyPath);
    resolvedCodexAuthPath_ = codexProvider_.resolvedAuthPath(settings_.customCodexPath);
}

AppState::~AppState() {
    shuttingDown_.store(true);
    notifyHwnd_.store(nullptr);
    // Give detached background workers a brief grace window to exit cleanly
    for (int i = 0; i < 40 && activeWorkers_.load() > 0; ++i) {
        Sleep(25);
    }
}

void AppState::setNotifyWindow(HWND hwnd) {
    notifyHwnd_.store(hwnd);
}

void AppState::postNotify(UINT msg) const {
    HWND hwnd = notifyHwnd_.load();
    if (hwnd && IsWindow(hwnd)) {
        PostMessageW(hwnd, msg, 0, 0);
    }
}

UiSnapshot AppState::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    UiSnapshot s;
    s.settings = settings_;
    s.activeTab = activeTab_;
    s.cursorPhase = cursorPhase_;
    s.cursor = cursor_;
    s.cursorTokenSource = cursorTokenSource_;
    s.antigravityPhase = agPhase_;
    s.agQuota = agQuota_;
    s.agCredits = agCredits_;
    s.agHistory = agHistory_;
    s.resolvedAgyPath = resolvedAgyPath_;
    s.codexPhase = codexPhase_;
    s.codex = codex_;
    s.codexHistory = codexHistory_;
    s.resolvedCodexAuthPath = resolvedCodexAuthPath_;
    s.lastUpdatedUnix = lastUpdatedUnix_;
    s.lastTokenDelta = lastTokenDelta_;
    s.lastTokenPulseSeq = tokenPulseSeq_;
    return s;
}

AppSettings AppState::settings() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return settings_;
}

void AppState::setActiveTab(PanelTab tab) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        activeTab_ = tab;
    }
    postNotify(WM_APP_STATE_UPDATED);
}

void AppState::updateSettings(const AppSettings& next, bool persist) {
    bool startupChanged = false;
    bool newStartup = next.launchAtStartup;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        startupChanged = (settings_.launchAtStartup != next.launchAtStartup);
        settings_ = next;
    }
    if (persist) {
        store_.saveSettings(next);
        if (startupChanged && !ConfigStore::isHomeOverridden()) {
            ConfigStore::setLaunchAtStartup(newStartup);
        }
    }
    postNotify(WM_APP_SETTINGS_CHANGED);
}

void AppState::saveWindowPosition(int x, int y) {
    AppSettings copy;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        settings_.hasSavedPosition = true;
        settings_.savedX = x;
        settings_.savedY = y;
        copy = settings_;
    }
    store_.saveSettings(copy);
}

void AppState::refreshAll() {
    refreshCursorAsync();
    refreshAntigravityAsync();
    refreshCodexAsync();
}

void AppState::refreshCursorAsync() {
    if (shuttingDown_.load()) return;
    if (fetchingCursor_.exchange(true)) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!cursor_) cursorPhase_ = LoadPhase::Loading();
    }
    postNotify(WM_APP_STATE_UPDATED);

    activeWorkers_.fetch_add(1);
    std::thread([this]() {
        runCursorFetch(false);
        fetchingCursor_.store(false);
        activeWorkers_.fetch_sub(1);
    }).detach();
}

void AppState::refreshAntigravityAsync() {
    if (shuttingDown_.load()) return;
    if (fetchingAg_.exchange(true)) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!agQuota_) agPhase_ = LoadPhase::Loading();
    }
    postNotify(WM_APP_STATE_UPDATED);

    activeWorkers_.fetch_add(1);
    std::thread([this]() {
        runAntigravityFetch(false);
        fetchingAg_.store(false);
        activeWorkers_.fetch_sub(1);
    }).detach();
}

void AppState::refreshCodexAsync() {
    if (shuttingDown_.load()) return;
    if (fetchingCodex_.exchange(true)) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!codex_) codexPhase_ = LoadPhase::Loading();
    }
    postNotify(WM_APP_STATE_UPDATED);

    activeWorkers_.fetch_add(1);
    std::thread([this]() {
        runCodexFetch();
        fetchingCodex_.store(false);
        activeWorkers_.fetch_sub(1);
    }).detach();
}

void AppState::refreshLocalTokensFastAsync() {
    if (shuttingDown_.load()) return;
    if (scanningLocal_.exchange(true)) return;
    activeWorkers_.fetch_add(1);
    std::thread([this]() {
        runLocalHistoryScan();
        scanningLocal_.store(false);
        activeWorkers_.fetch_sub(1);
    }).detach();
}

void AppState::loadAllBlocking() {
    std::thread tc([this]() { runCursorFetch(true); });
    std::thread ta([this]() { runAntigravityFetch(true); });
    std::thread tg([this]() { runCodexFetch(); });
    if (tc.joinable()) tc.join();
    if (ta.joinable()) ta.join();
    if (tg.joinable()) tg.join();
}

void AppState::runLocalHistoryScan() {
    if (shuttingDown_.load()) return;
    std::string customCodex;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        customCodex = settings_.customCodexPath;
    }
    auto hist = antigravityProvider_.scanLocalHistory();
    auto gptHist = codexProvider_.scanLocalHistory(customCodex);
    bool pulse = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const CodexLocalHistorySnapshot* gptForToday = nullptr;
        if (gptHist.hasAnyData()) gptForToday = &gptHist;
        else if (codexHistory_) gptForToday = &*codexHistory_;
        uint64_t newToday = 0;
        if (countGrokToday(settings_.displayMode) && cursor_ && cursor_->todayTokens) {
            newToday += *cursor_->todayTokens;
        }
        if (countAntigravityToday(settings_.displayMode)) {
            newToday += hist.today(settings_.includeCliTokens).totalTokens();
        }
        if (countGptToday(settings_.displayMode) && gptForToday) {
            newToday += gptForToday->todayTokens;
        }
        if (prevTodayTokens_.has_value() && newToday > *prevTodayTokens_) {
            lastTokenDelta_ = static_cast<int64_t>(newToday - *prevTodayTokens_);
            ++tokenPulseSeq_;
            pulse = true;
        }
        prevTodayTokens_ = newToday;
        agHistory_ = std::move(hist);
        if (gptHist.hasAnyData() || !codexHistory_) {
            codexHistory_ = std::move(gptHist);
        }
    }
    if (pulse) {
        postNotify(WM_APP_TOKEN_PULSE);
    }
    postNotify(WM_APP_STATE_UPDATED);
}

void AppState::runCodexFetch() {
    if (shuttingDown_.load()) return;
    auto t0 = std::chrono::steady_clock::now();
    std::string customCodex;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        customCodex = settings_.customCodexPath;
        resolvedCodexAuthPath_ = codexProvider_.resolvedAuthPath(customCodex);
    }

    // Detect account switch or logout via non-reversible fingerprint
    std::string nextFp;
    if (auto localAuth = codexProvider_.readLocalAuth(customCodex)) {
        nextFp = accountFingerprint(localAuth->accountId, localAuth->email.value_or(""));
    }

    // Fast read-only Codex SQLite thread token scan (~2ms)
    auto localHist = codexProvider_.scanLocalHistory(customCodex);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (localHist.hasAnyData()) codexHistory_ = std::move(localHist);
    }

    auto res = codexProvider_.fetchUsage(customCodex);
    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - t0).count();
    if (!res.ok()) {
        Diagnostics::log("Codex GPT fetch failed: " + res.error + " (" + std::to_string(elapsed) + "s)");
        bool authError = (nextFp.empty() ||
                          res.error.find("HTTP 401") != std::string::npos ||
                          res.error.find("HTTP 403") != std::string::npos);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            bool accountChanged = (!lastCodexAccountFp_.empty() && nextFp != lastCodexAccountFp_);
            if (authError || accountChanged) {
                codex_.reset();
                lastCodexAccountFp_ = nextFp;
                codexPhase_ = LoadPhase::Failed(res.error);
            } else if (!codex_) {
                codexPhase_ = LoadPhase::Failed(res.error);
            }
        }
        postNotify(WM_APP_STATE_UPDATED);
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        lastCodexAccountFp_ = nextFp;
        codex_ = std::move(*res.value);
        codexPhase_ = LoadPhase::Loaded();
        lastUpdatedUnix_ = Formatting::nowUnixSec();
    }
    Diagnostics::log("Codex GPT fetch OK (" + std::to_string(elapsed) + "s)");
    postNotify(WM_APP_STATE_UPDATED);
}

void AppState::runCursorFetch(bool waitSecondary) {
    if (shuttingDown_.load()) return;
    auto t0 = std::chrono::steady_clock::now();
    auto resolved = cursorProvider_.auth().resolveToken();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        cursorTokenSource_ = resolved.encryptedLocalStorage
                                 ? "本地已加密（需手动配置）"
                                 : cursorTokenSourceText(resolved.source);
    }

    if (!resolved.token || resolved.token->empty()) {
        Diagnostics::log(resolved.encryptedLocalStorage
                             ? "Grok/Cursor fetch: failed to decrypt cursor-safe-storage accessToken"
                             : "Grok/Cursor fetch: no accessToken found");
        {
            std::lock_guard<std::mutex> lock(mutex_);
            cursor_.reset();
            lastCursorAccountFp_.clear();
            cursorPhase_ = LoadPhase::Failed(
                resolved.encryptedLocalStorage
                    ? "本地 accessToken 使用 safe-storage 加密，自动解密失败。请点击「配置 Token」手动粘贴（加密存于本机凭据管理器）。"
                    : "未找到 Grok accessToken：可在设置中粘贴 token，或先登录本地客户端。");
        }
        postNotify(WM_APP_STATE_UPDATED);
        return;
    }

    std::string curFp = accountFingerprint(*resolved.token, resolved.email.value_or(""));
    auto res = cursorProvider_.api().fetchPeriodUsage(*resolved.token, 25000);
    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - t0).count();
    if (!res.ok()) {
        Diagnostics::log("Grok/Cursor fetch failed: " + res.error + " (" + std::to_string(elapsed) + "s)");
        bool authError = (res.error.find("401") != std::string::npos ||
                          res.error.find("403") != std::string::npos ||
                          res.error.find("失效") != std::string::npos);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            bool accountChanged = (!lastCursorAccountFp_.empty() && curFp != lastCursorAccountFp_);
            if (authError || accountChanged) {
                cursor_.reset();
                lastCursorAccountFp_ = curFp;
                cursorPhase_ = LoadPhase::Failed("Grok 请求失败：" + res.error);
            } else if (!cursor_) {
                cursorPhase_ = LoadPhase::Failed("Grok 请求失败：" + res.error);
            }
        }
        postNotify(WM_APP_STATE_UPDATED);
        return;
    }

    PeriodUsage usage = std::move(*res.value);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        bool sameAccount = (!lastCursorAccountFp_.empty() && curFp == lastCursorAccountFp_);
        lastCursorAccountFp_ = curFp;

        CursorSnapshot snap;
        snap.usage = usage;
        // Only carry over secondary fields while refreshing the SAME account; never inherit across account switch!
        snap.planName = (sameAccount && cursor_) ? cursor_->planName : std::nullopt;
        snap.email = resolved.email ? resolved.email : ((sameAccount && cursor_) ? cursor_->email : std::nullopt);
        snap.membership = resolved.membership ? resolved.membership : ((sameAccount && cursor_) ? cursor_->membership : std::nullopt);
        snap.tokenSource = resolved.source;
        snap.breakdown = (sameAccount && cursor_) ? cursor_->breakdown : std::nullopt;
        snap.todayTokens = (sameAccount && cursor_) ? cursor_->todayTokens : std::nullopt;
        snap.fetchedAtUnix = Formatting::nowUnixSec();
        cursor_ = std::move(snap);
        cursorPhase_ = LoadPhase::Loaded();
        lastUpdatedUnix_ = Formatting::nowUnixSec();
    }
    Diagnostics::log("Grok/Cursor fetch primary OK (" + std::to_string(elapsed) + "s)");
    postNotify(WM_APP_STATE_UPDATED);

    std::string tokenCopy = *resolved.token;
    auto loadSecondary = [this, tokenCopy, usage, curFp]() {
        if (shuttingDown_.load()) return;
        std::optional<PlanInfo> plan;
        std::optional<AggregatedUsageEventsResponse> agg;
        std::optional<AggregatedUsageEventsResponse> todayAgg;
        int64_t dayStartMs = Formatting::startOfLocalTodayUnixSec(0) * 1000;
        int64_t nowMs = Formatting::nowUnixSec() * 1000;
        std::thread tp([&]() { plan = cursorProvider_.api().fetchPlanInfo(tokenCopy); });
        std::thread ta([&]() { agg = cursorProvider_.api().fetchAggregatedUsageEvents(tokenCopy); });
        std::thread tt([&]() {
            todayAgg = cursorProvider_.api().fetchAggregatedUsageEvents(tokenCopy, 20000, dayStartMs, nowMs);
        });
        if (tp.joinable()) tp.join();
        if (ta.joinable()) ta.join();
        if (tt.joinable()) tt.join();
        if (shuttingDown_.load()) return;

        bool changed = false;
        bool pulse = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (cursor_ && lastCursorAccountFp_ == curFp) {
                if (plan && plan->planName && !plan->planName->empty()) {
                    cursor_->planName = plan->planName;
                    changed = true;
                }
                if (agg) {
                    // Always overwrite (including clearing to nullopt if new cycle/account has 0 events)
                    cursor_->breakdown = CursorProvider::computeBreakdown(usage, *agg);
                    changed = true;
                }
                if (todayAgg) {
                    if (auto todayBd = CursorProvider::computeBreakdown(usage, *todayAgg)) {
                        cursor_->todayTokens = todayBd->totalTokens();
                    } else {
                        cursor_->todayTokens = 0;
                    }
                    changed = true;
                    uint64_t newToday = 0;
                    if (countGrokToday(settings_.displayMode) && cursor_->todayTokens) {
                        newToday += *cursor_->todayTokens;
                    }
                    if (countAntigravityToday(settings_.displayMode) && agHistory_) {
                        newToday += agHistory_->today(settings_.includeCliTokens).totalTokens();
                    }
                    if (countGptToday(settings_.displayMode) && codexHistory_) {
                        newToday += codexHistory_->todayTokens;
                    }
                    if (prevTodayTokens_.has_value() && newToday > *prevTodayTokens_) {
                        lastTokenDelta_ = static_cast<int64_t>(newToday - *prevTodayTokens_);
                        ++tokenPulseSeq_;
                        pulse = true;
                    }
                    prevTodayTokens_ = newToday;
                }
            }
        }
        if (pulse) postNotify(WM_APP_TOKEN_PULSE);
        if (changed) postNotify(WM_APP_STATE_UPDATED);
    };

    if (waitSecondary) {
        loadSecondary();
    } else {
        activeWorkers_.fetch_add(1);
        std::thread([this, fn = std::move(loadSecondary)]() {
            fn();
            activeWorkers_.fetch_sub(1);
        }).detach();
    }
}

void AppState::runAntigravityFetch(bool waitCredits) {
    if (shuttingDown_.load()) return;
    auto t0 = std::chrono::steady_clock::now();

    std::string customAgy;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        customAgy = settings_.customAgyPath;
        resolvedAgyPath_ = antigravityProvider_.resolvedCLIPath(customAgy);
    }

    // 1) Fast local SQLite + Protobuf scan first (sub-millisecond when cached)
    runLocalHistoryScan();

    if (shuttingDown_.load()) return;

    // 2) Official zero-token `agy.exe -p /usage --output-format json`
    auto quotaRes = antigravityProvider_.fetchQuotaSummary(customAgy);
    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - t0).count();
    if (!quotaRes.ok()) {
        Diagnostics::log("Antigravity quota failed: " + quotaRes.error + " (" + std::to_string(elapsed) + "s)");
        bool authError = (quotaRes.error.find("未登录") != std::string::npos ||
                          quotaRes.error.find("已过期") != std::string::npos);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (authError) {
                agQuota_.reset();
                agCredits_.reset();
                agPhase_ = LoadPhase::Failed(quotaRes.error);
            } else if (!agQuota_) {
                agPhase_ = LoadPhase::Failed(quotaRes.error);
            }
        }
        postNotify(WM_APP_STATE_UPDATED);
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto q = std::move(*quotaRes.value);
        if (!q.credits && agCredits_) q.credits = agCredits_;
        resolvedAgyPath_ = q.cliPath;
        agQuota_ = std::move(q);
        agPhase_ = LoadPhase::Loaded();
        lastUpdatedUnix_ = Formatting::nowUnixSec();
    }
    Diagnostics::log("Antigravity quota OK (" + std::to_string(elapsed) + "s)");
    postNotify(WM_APP_STATE_UPDATED);

    auto loadCredits = [this, customAgy]() {
        if (shuttingDown_.load()) return;
        auto credits = antigravityProvider_.fetchCredits(customAgy);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            agCredits_ = credits;
            if (agQuota_) agQuota_->credits = credits;
        }
        postNotify(WM_APP_STATE_UPDATED);
    };

    if (waitCredits) {
        loadCredits();
    } else {
        activeWorkers_.fetch_add(1);
        std::thread([this, fn = std::move(loadCredits)]() {
            fn();
            activeWorkers_.fetch_sub(1);
        }).detach();
    }
}

std::string AppState::saveManualCursorToken(const std::string& token) {
    std::string t = Formatting::trim(token);
    if (t.empty()) return "Token 为空，请粘贴后再保存";
    if (store_.saveCursorTokenToCredMan(t)) {
        refreshCursorAsync();
        return "已保存到 Windows 凭据管理器 ✓（加密存储）";
    }
    if (store_.saveCursorTokenToDpapiFile(t)) {
        refreshCursorAsync();
        return "已通过 Windows DPAPI 加密保存到本地配置 ✓";
    }
    return "保存失败：无法写入 Windows 凭据管理器或 DPAPI 配置";
}

std::string AppState::clearManualCursorToken() {
    bool a = store_.clearCursorTokenFromCredMan();
    bool b = store_.clearCursorTokenFromDpapiFile();
    refreshCursorAsync();
    return (a || b) ? "已清除手动 Token，将回退到本地自动读取 ✓" : "当前没有手动保存的 Token";
}

std::string AppState::saveCustomAgyPath(const std::string& path) {
    std::string trimmed = Formatting::trim(path);
    if (trimmed.empty()) {
        return resetCustomAgyPath();
    }
    auto resolved = antigravityProvider_.resolvedCLIPath(trimmed);
    if (!resolved) {
        return "路径不存在或不可执行：" + trimmed;
    }
    AppSettings s = settings();
    s.customAgyPath = trimmed;
    updateSettings(s, true);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        resolvedAgyPath_ = resolved;
    }
    refreshAntigravityAsync();
    return "已保存 agy 路径 ✓";
}

std::string AppState::resetCustomAgyPath() {
    AppSettings s = settings();
    s.customAgyPath.clear();
    updateSettings(s, true);
    auto resolved = antigravityProvider_.resolvedCLIPath("");
    {
        std::lock_guard<std::mutex> lock(mutex_);
        resolvedAgyPath_ = resolved;
    }
    refreshAntigravityAsync();
    if (resolved) {
        return "已恢复自动检测（" + Formatting::abbreviateHomePath(*resolved) + "）";
    }
    return "已重置，未在默认路径发现 agy.exe";
}

std::string AppState::saveCustomCodexPath(const std::string& path) {
    std::string trimmed = Formatting::trim(path);
    if (trimmed.empty()) {
        return resetCustomCodexPath();
    }
    auto resolved = codexProvider_.resolvedAuthPath(trimmed);
    if (!resolved) {
        return "未找到 auth.json：" + trimmed;
    }
    AppSettings s = settings();
    s.customCodexPath = trimmed;
    updateSettings(s, true);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        resolvedCodexAuthPath_ = resolved;
    }
    refreshCodexAsync();
    return "已保存 Codex 路径 ✓";
}

std::string AppState::resetCustomCodexPath() {
    AppSettings s = settings();
    s.customCodexPath.clear();
    updateSettings(s, true);
    auto resolved = codexProvider_.resolvedAuthPath("");
    {
        std::lock_guard<std::mutex> lock(mutex_);
        resolvedCodexAuthPath_ = resolved;
    }
    refreshCodexAsync();
    if (resolved) {
        return "已恢复自动检测（" + Formatting::abbreviateHomePath(*resolved) + "）";
    }
    return "已重置，未在默认路径发现 ~/.codex/auth.json";
}

} // namespace gg
