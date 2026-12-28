#include "Tools/SelfCheck.h"
#include "Core/ConfigStore.h"
#include "Core/Formatting.h"
#include "Providers/Antigravity/AntigravityProvider.h"
#include "Providers/Codex/CodexProvider.h"
#include "Providers/Cursor/CursorProvider.h"

#include <windows.h>
#include <objbase.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

namespace gg {

namespace {

bool probeIsolatedCredMan(const ConfigStore& store) {
    GUID g{};
    CoCreateGuid(&g);
    wchar_t target[128]{};
    std::swprintf(target, 128, L"GGUsage/selfcheck-%08lX%04X", g.Data1, g.Data2);
    std::string val = "probe-credman-ok-" + std::to_string(g.Data1);

    bool saved = store.saveCursorTokenToCredMan(val, target);
    auto loaded = store.loadCursorTokenFromCredMan(target);
    bool cleared = store.clearCursorTokenFromCredMan(target);
    return saved && loaded.has_value() && *loaded == val && cleared;
}

bool probeIsolatedDpapiConfig() {
    wchar_t tmpBase[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmpBase);
    GUID g{};
    CoCreateGuid(&g);
    wchar_t sub[128]{};
    std::swprintf(sub, 128, L"ggusage-selfcheck-%08lX%04X", g.Data1, g.Data2);
    std::wstring tmpDir = std::wstring(tmpBase) + sub;

    SetEnvironmentVariableW(L"GGUSAGE_HOME", tmpDir.c_str());
    ConfigStore tempStore;
    std::string val = "probe-dpapi-ok-" + std::to_string(g.Data1);
    bool saved = tempStore.saveCursorTokenToDpapiFile(val);
    auto loaded = tempStore.loadCursorTokenFromDpapiFile();
    bool cleared = tempStore.clearCursorTokenFromDpapiFile();

    AppSettings s;
    s.glassOpacity = 0.72f;
    s.refreshIntervalSec = 120;
    s.agentOrder = parseAgentOrder("gpt,grok,gemini");
    bool sSaved = tempStore.saveSettings(s);
    auto sLoaded = tempStore.loadSettings();
    bool sOk = sSaved && std::abs(sLoaded.glassOpacity - 0.72f) < 0.01f && sLoaded.refreshIntervalSec == 120
        && serializeAgentOrder(sLoaded.agentOrder) == "gpt,grok,gemini"
        && panelTabVisualSlot(PanelTab::Overview, sLoaded.agentOrder) == 0
        && panelTabVisualSlot(PanelTab::Gpt, sLoaded.agentOrder) == 1
        && panelTabVisualSlot(PanelTab::Cursor, sLoaded.agentOrder) == 2
        && panelTabVisualSlot(PanelTab::Antigravity, sLoaded.agentOrder) == 3;

    AppSettings defaults;
    bool defaultSaved = tempStore.saveSettings(defaults);
    auto defaultLoaded = tempStore.loadSettings();
    bool defaultOk = defaultSaved && serializeAgentOrder(defaultLoaded.agentOrder) == "grok,gemini,gpt"
        && serializeAgentOrder(parseAgentOrder("bogus")) == "grok,gemini,gpt";
    sOk = sOk && defaultOk;

    SetEnvironmentVariableW(L"GGUSAGE_HOME", nullptr);
    DeleteFileW((tmpDir + L"\\config.json").c_str());
    RemoveDirectoryW(tmpDir.c_str());

    return saved && loaded.has_value() && *loaded == val && cleared && sOk;
}

} // namespace

int SelfCheck::run() {
    std::vector<std::string> lines;
    bool failed = false;

    ConfigStore store;
    CursorProvider cursorProvider(store);
    AntigravityProvider agProvider(store);
    CodexProvider codexProvider(store);

    lines.push_back("=== GGUsage Windows Self-Check (Grok · Antigravity 2.0 · GPT/Codex) ===");

    // 1) Grok
    lines.push_back("");
    lines.push_back("[Grok]");
    auto resolved = cursorProvider.auth().resolveToken();
    bool cursorOk = false;
    switch (resolved.source) {
        case CursorTokenSource::Manual:
            lines.push_back("  [ok] token 来源：手动加密保存");
            break;
        case CursorTokenSource::Auto: {
            std::string extra;
            if (resolved.email) extra += " (email: " + *resolved.email + ")";
            if (resolved.membership) extra += " (plan: " + *resolved.membership + ")";
            lines.push_back("  [ok] token 来源：Cursor 本地自动读取" + extra);
            break;
        }
        case CursorTokenSource::None:
            if (resolved.encryptedLocalStorage) {
                lines.push_back("  [warn] 本地 accessToken 使用 cursor-safe-storage 加密，自动解密失败，请在设置中手动粘贴 accessToken");
            } else {
                lines.push_back("  [warn] 未找到 Cursor accessToken（无手动 token，也未检测到本机 Cursor 登录态）");
            }
            break;
    }

    if (resolved.token && !resolved.token->empty()) {
        auto res = cursorProvider.api().fetchPeriodUsage(*resolved.token, 25000);
        if (res.ok()) {
            cursorOk = true;
            const auto& usage = *res.value;
            lines.push_back("  [ok] GetCurrentPeriodUsage HTTP 200");
            if (usage.planUsage) {
                char buf[128];
                std::snprintf(buf, sizeof(buf), "  [ok] Grok Models (autoPercentUsed): %.2f%%",
                              usage.planUsage->autoPercentUsed.value_or(-1.0));
                lines.push_back(buf);
                std::snprintf(buf, sizeof(buf), "  [ok] Other Models (apiPercentUsed): %.2f%%",
                              usage.planUsage->apiPercentUsed.value_or(-1.0));
                lines.push_back(buf);
            }
            if (usage.billingCycleStart && usage.billingCycleEnd) {
                lines.push_back("  [ok] 计费周期: " + Formatting::msDate(usage.billingCycleStart) + " -> " + Formatting::msDate(usage.billingCycleEnd));
            }
            if (auto info = cursorProvider.api().fetchPlanInfo(*resolved.token)) {
                char buf[160];
                std::snprintf(buf, sizeof(buf), "  [ok] GetPlanInfo: %s %s (included $%.2f)",
                              info->planName.value_or("?").c_str(),
                              info->price.value_or("").c_str(),
                              info->includedAmountCents.value_or(0.0) / 100.0);
                lines.push_back(buf);
            }
            if (auto agg = cursorProvider.api().fetchAggregatedUsageEvents(*resolved.token)) {
                if (auto bd = CursorProvider::computeBreakdown(usage, *agg)) {
                    char buf[200];
                    std::snprintf(buf, sizeof(buf),
                                  "  [ok] GetAggregatedUsageEvents: Cursor $%.2f / Other $%.2f (合计 $%.2f)",
                                  bd->cursorCents / 100.0, bd->otherCents / 100.0, bd->totalCents() / 100.0);
                    lines.push_back(buf);
                    lines.push_back("  [ok] Grok 本周期 Token: " + Formatting::tokens(bd->totalTokens()));
                    int64_t dayStartMs = Formatting::startOfLocalTodayUnixSec(0) * 1000;
                    int64_t nowMs = Formatting::nowUnixSec() * 1000;
                    if (auto todayAgg = cursorProvider.api().fetchAggregatedUsageEvents(*resolved.token, 20000, dayStartMs, nowMs)) {
                        if (auto todayBd = CursorProvider::computeBreakdown(usage, *todayAgg)) {
                            lines.push_back("  [ok] Grok 今日 Token: " + Formatting::tokens(todayBd->totalTokens()));
                        } else {
                            lines.push_back("  [ok] Grok 今日 Token: 0");
                        }
                    } else {
                        lines.push_back("  [warn] Grok 今日用量未返回");
                    }
                    if (!bd->topModels.empty()) {
                        std::snprintf(buf, sizeof(buf), "  [ok] Top 模型: %s $%.2f",
                                      bd->topModels[0].name.c_str(), bd->topModels[0].cents / 100.0);
                        lines.push_back(buf);
                    }
                } else {
                    lines.push_back("  [ok] GetAggregatedUsageEvents: 本周期暂无聚合消耗明细");
                }
            }
        } else {
            lines.push_back("  [FAIL] Cursor API 请求失败: " + res.error);
            failed = true;
        }
    }

    // 2) Antigravity 2.0
    lines.push_back("");
    lines.push_back("[Antigravity 2.0 · Gemini]");
    bool agOk = false;

    auto tCold0 = std::chrono::steady_clock::now();
    auto hist = agProvider.scanLocalHistory();
    auto coldMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - tCold0).count();

    auto tWarm0 = std::chrono::steady_clock::now();
    (void)agProvider.scanLocalHistory();
    auto warmMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - tWarm0).count();

    lines.push_back(
        "  [ok] 本地对话库扫描: 桌面端 " + std::to_string(hist.desktopSessionCount) + " 库"
        "（今日 " + Formatting::tokens(hist.desktopToday.totalTokens()) +
        " / 7天 " + Formatting::tokens(hist.desktopLast7Days.totalTokens()) +
        " / 累计 " + Formatting::tokens(hist.desktopAllTime.totalTokens()) + " tokens），CLI " +
        std::to_string(hist.cliSessionCount) + " 库 (冷扫描 " + std::to_string(coldMs) +
        "ms, 增量缓存 " + std::to_string(warmMs) + "ms)");

    const auto& topList = !hist.topModelsAll7Days.empty() ? hist.topModelsAll7Days : hist.topModelsAllAllTime;
    if (!topList.empty()) {
        lines.push_back("  [ok] 本地消耗最高模型: " + topList[0].model + " (" +
                        Formatting::tokens(topList[0].totals.totalTokens()) + " tokens, " +
                        std::to_string(topList[0].totals.turns) + " 轮)");
    }

    if (auto bin = agProvider.resolvedCLIPath()) {
        lines.push_back("  [ok] agy CLI 路径: " + *bin);
        auto qRes = agProvider.fetchQuotaSummary();
        if (qRes.ok()) {
            agOk = true;
            const auto& quota = *qRes.value;
            lines.push_back("  [ok] agy /usage 成功 (v" + quota.cliVersion.value_or("?") + ", " +
                            std::to_string(quota.groups.size()) + " 个配额组)");
            for (const auto& g : quota.groups) {
                std::string summary;
                for (size_t i = 0; i < g.buckets.size(); ++i) {
                    const auto& b = g.buckets[i];
                    if (i > 0) summary += " | ";
                    summary += windowShortLabel(b.windowKind) + " 已用 " +
                               (b.usageKnown() ? Formatting::percent1(b.usedPercent()) : "n/a");
                    if (auto cd = b.countdownText()) summary += " (" + *cd + "重置)";
                }
                lines.push_back("       - " + g.displayTitle + ": " + summary);
            }
            if (auto compact = quota.compactPercentTitle()) {
                lines.push_back("  [ok] Gemini 原厂胶囊摘要: Gemini " + *compact);
            }
            if (auto credits = agProvider.fetchCredits()) {
                lines.push_back("  [ok] agy /credits: remaining_credits = " + Formatting::credits(credits->remainingCredits));
            } else {
                lines.push_back("  [warn] agy /credits 未返回数据（不影响主配额展示）");
            }
        } else {
            lines.push_back("  [FAIL] Antigravity /usage 失败: " + qRes.error);
            failed = true;
        }
    } else {
        lines.push_back("  [warn] 未检测到 agy.exe（本地 Token 历史仍可用；安装 agy 可显示实时 5h/周配额）");
    }

    // 3) GPT / Codex 订阅余额与本地 Token 验证
    lines.push_back("");
    lines.push_back("[GPT · Codex]");
    bool gptOk = false;
    auto gptHist = codexProvider.scanLocalHistory();
    if (gptHist.hasAnyData()) {
        lines.push_back(
            "  [ok] Codex 本地会话库: " + std::to_string(gptHist.totalSessions) + " 会话"
            "（今日 " + Formatting::tokens(gptHist.todayTokens) +
            " / 7天 " + Formatting::tokens(gptHist.last7DaysTokens) +
            " / 累计 " + Formatting::tokens(gptHist.allTimeTokens) + " tokens）");
        const auto& gTop = !gptHist.topModels7Days.empty() ? gptHist.topModels7Days : gptHist.topModelsAllTime;
        if (!gTop.empty()) {
            lines.push_back("  [ok] GPT 消耗最高模型: " + gTop[0].model + " (" +
                            Formatting::tokens(gTop[0].totalTokens) + " tokens, " +
                            std::to_string(gTop[0].sessions) + " 次会话)");
        }
    } else {
        lines.push_back("  [warn] 未检测到 ~/.codex/state_*.sqlite 本地会话记录");
    }

    if (auto authPath = codexProvider.resolvedAuthPath()) {
        lines.push_back("  [ok] Codex auth 路径: " + Formatting::abbreviateHomePath(*authPath));
        auto gRes = codexProvider.fetchUsage();
        if (gRes.ok()) {
            gptOk = true;
            const auto& g = *gRes.value;
            lines.push_back("  [ok] ChatGPT /wham/usage 成功 (" + g.subtitle() + ")");
            if (g.primaryWindow) {
                std::string cd = g.primaryWindow->countdownText().value_or("");
                lines.push_back("       - " + g.primaryWindow->label + ": 剩余 " +
                                Formatting::percent1(g.primaryWindow->remainingPercent()) +
                                " (已用 " + Formatting::percent1(g.primaryWindow->usedPercent) +
                                (cd.empty() ? ")" : (", " + cd + "重置)")));
            }
            if (g.secondaryWindow) {
                std::string cd = g.secondaryWindow->countdownText().value_or("");
                lines.push_back("       - " + g.secondaryWindow->label + ": 剩余 " +
                                Formatting::percent1(g.secondaryWindow->remainingPercent()) +
                                " (已用 " + Formatting::percent1(g.secondaryWindow->usedPercent) +
                                (cd.empty() ? ")" : (", " + cd + "重置)")));
            }
            lines.push_back("  [ok] GPT Credits: " + (g.credits.unlimited ? std::string("无限") : g.credits.balance) +
                            " · 重置额度: " + std::to_string(g.credits.resetCreditsAvailable));
            if (g.subscription && g.subscription->hasRenewalDate()) {
                lines.push_back("  [ok] GPT 订阅有效期: " + g.subscription->leftLabel() +
                                " (" + g.subscription->rightCountdown() + ")");
            }
        } else {
            lines.push_back("  [warn] GPT 订阅余额查询未返回实时数据: " + gRes.error);
        }
    } else {
        lines.push_back("  [warn] 未检测到 ~/.codex/auth.json（安装并登录 Codex 后可显示 GPT 订阅余额）");
    }

    // 4) Windows Secure Storage Verification (isolated!)
    lines.push_back("");
    lines.push_back("[Storage]");
    bool credOk = probeIsolatedCredMan(store);
    lines.push_back(credOk
                        ? "  [ok] Windows 凭据管理器隔离读写/清除正常"
                        : "  [warn] Windows 凭据管理器不可用（将自动使用 DPAPI 加密兜底）");

    bool dpapiOk = probeIsolatedDpapiConfig();
    lines.push_back(dpapiOk
                        ? "  [ok] Windows DPAPI 加密配置与设置隔离读写正常"
                        : "  [FAIL] DPAPI 加密配置写入失败");
    if (!dpapiOk) failed = true;

    if (!cursorOk && !agOk && !gptOk && !hist.hasAnyData() && !gptHist.hasAnyData()) {
        lines.push_back("");
        lines.push_back("[FAIL] Cursor 与 Antigravity 2.0 均未获取到有效数据");
        failed = true;
    }

    for (const auto& l : lines) {
        std::cout << l << "\n";
    }
    std::cout.flush();
    return failed ? 1 : 0;
}

} // namespace gg
