#include <windows.h>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "core/config.hpp"
#include "core/i18n.hpp"
#include "core/mod_context.hpp"
#include "core/theme.hpp"
#include "core/rdr_engine.hpp"
#include "core/gambling_game.hpp"
#include "core/overlay_host.hpp"
#include "games/poker/poker_game.hpp"
#include "games/blackjack/blackjack_game.hpp"
#include "games/liars_dice/liars_dice_game.hpp"
#include "games/five_finger_fillet/fillet_game.hpp"
#include "games/horseshoes/horseshoes_game.hpp"
#include "games/arm_wrestling/arm_wrestling_game.hpp"

namespace {

std::atomic<bool> g_running{ false };
HANDLE g_workerThread = nullptr;
HMODULE g_selfModule = nullptr;

/**
 * Converts a UTF-16 wide string to UTF-8 for log file output.
 */
std::string wideToUtf8(const std::wstring& ws) {
    if (ws.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

/**
 * Appends an error diagnostic line to RDR.EasyGambling.log next to the ASI module.
 */
void appendErrorLog(HMODULE hModule, const std::wstring& message) {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(hModule, path, MAX_PATH);
    std::filesystem::path logPath(path);
    logPath.replace_extension(L".log");
    std::ofstream out(logPath, std::ios::out | std::ios::binary | std::ios::app);
    if (!out.is_open()) return;
    out << "[RDR.EasyGambling ERROR] " << wideToUtf8(message) << "\n";
}

/**
 * Background worker thread that loads configuration, locale JSON, and theme JSON files,
 * initializes the shared RAGE engine reader and registered gambling minigame modules,
 * polls hotkeys while RDR.exe is focused, and updates the shared overlay host.
 */
DWORD WINAPI WorkerThreadProc(LPVOID) {
    ModConfig cfg;
    cfg.load(g_selfModule);

    I18n i18n;
    if (!i18n.load(g_selfModule, cfg.language)) {
        appendErrorLog(g_selfModule, i18n.lastError());
    }

    Theme theme;
    if (!theme.load(g_selfModule, cfg.theme)) {
        appendErrorLog(g_selfModule, theme.lastError());
    }

    RdrEngine engine;
    for (int attempt = 0; attempt < 20 && g_running.load(); ++attempt) {
        if (engine.init()) break;
        Sleep(250);
    }
    if (!engine.isInitialized() || !g_running.load()) {
        appendErrorLog(g_selfModule, L"Failed to locate rage::scrThread::sm_Threads in RDR.exe.");
        return 0;
    }

    OverlayHost overlay;
    if (!overlay.init()) {
        appendErrorLog(g_selfModule, L"Failed to initialize GDI+ layered overlay window.");
        return 0;
    }

    std::vector<std::unique_ptr<IGamblingGame>> games;
    games.push_back(std::make_unique<PokerGame>());
    games.push_back(std::make_unique<BlackjackGame>());
    games.push_back(std::make_unique<LiarsDiceGame>());
    games.push_back(std::make_unique<FiveFingerFilletGame>());
    games.push_back(std::make_unique<HorseshoesGame>());
    games.push_back(std::make_unique<ArmWrestlingGame>());

    ModSuiteContext modCtx;
    modCtx.init();

    bool prevToggleDown = false;
    bool prevOpt1Down   = false;
    bool prevOpt2Down   = false;
    IGamblingGame* lastActiveGame = nullptr;

    auto isDigitOrKeyDown = [](int vk) -> bool {
        if (vk <= 0) return false;
        if ((GetAsyncKeyState(vk) & 0x8000) != 0) return true;
        if (vk >= '0' && vk <= '9') {
            int numpadVk = VK_NUMPAD0 + (vk - '0');
            if ((GetAsyncKeyState(numpadVk) & 0x8000) != 0) return true;
        }
        return false;
    };

    while (g_running.load()) {
        bool forceRedraw = false;

        HWND fg = GetForegroundWindow();
        DWORD fgPid = 0;
        if (fg) GetWindowThreadProcessId(fg, &fgPid);
        bool isOurGameFocused = (fgPid == GetCurrentProcessId());

        IGamblingGame* activeGame = nullptr;
        for (const auto& game : games) {
            if (game->isEnabled(cfg) && game->poll(engine)) {
                activeGame = game.get();
                break;
            }
        }

        modCtx.setGamblingActive(activeGame != nullptr);

        if (activeGame != lastActiveGame) {
            cfg.filletAutoPress = false;
            cfg.horseshoesAutoRelease = false;
            cfg.armWrestlingAutoWrestle = false;
            engine.input().clearHeldAction();
            lastActiveGame = activeGame;
            prevOpt1Down = false;
            prevOpt2Down = false;
            forceRedraw = true;
        }

        if (isOurGameFocused && activeGame != nullptr) {
            if (cfg.toggleKey > 0) {
                bool down = (GetAsyncKeyState(cfg.toggleKey) & 0x8000) != 0;
                if (down && !prevToggleDown) {
                    cfg.enabled = !cfg.enabled;
                    forceRedraw = true;
                }
                prevToggleDown = down;
            }

            int opt1Key = activeGame->primaryOptionKey();
            bool opt1Down = isDigitOrKeyDown(opt1Key) || (cfg.peekDeckKey > 0 && isDigitOrKeyDown(cfg.peekDeckKey));
            if (opt1Down && !prevOpt1Down) {
                activeGame->onSecondaryHotkey(cfg);
                forceRedraw = true;
            }
            prevOpt1Down = opt1Down;

            int opt2Key = activeGame->secondaryOptionKey();
            bool opt2Down = isDigitOrKeyDown(opt2Key);
            if (opt2Down && !prevOpt2Down) {
                if (activeGame->onTertiaryHotkey(cfg, engine)) {
                    forceRedraw = true;
                }
            }
            prevOpt2Down = opt2Down;
        } else {
            prevToggleDown = (cfg.toggleKey > 0) && ((GetAsyncKeyState(cfg.toggleKey) & 0x8000) != 0);
            prevOpt1Down = false;
            prevOpt2Down = false;
        }

        if (activeGame) {
            engine.input().refreshBindingsIfDue();
            activeGame->tickAssist(cfg, isOurGameFocused, engine);
        }
        engine.input().tickFallbackRelease();

        overlay.tick(activeGame, cfg, i18n, theme, forceRedraw);

        int sleepMs = activeGame ? activeGame->preferredPollIntervalMs() : 250;
        Sleep(static_cast<DWORD>(sleepMs));
    }

    modCtx.setGamblingActive(false);
    modCtx.shutdown();
    engine.shutdown();
    overlay.shutdown();
    return 0;
}

}

/**
 * ASI plugin entry point that spawns and cleanly tears down the background worker thread.
 */
BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved) {
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        g_selfModule = hModule;
        g_running.store(true);
        g_workerThread = CreateThread(nullptr, 0, WorkerThreadProc, nullptr, 0, nullptr);
    } else if (ul_reason_for_call == DLL_PROCESS_DETACH) {
        g_running.store(false);
        if (g_workerThread && lpReserved == nullptr) {
            WaitForSingleObject(g_workerThread, 1500);
            CloseHandle(g_workerThread);
            g_workerThread = nullptr;
        }
    }
    return TRUE;
}
