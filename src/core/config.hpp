#pragma once

#include <windows.h>
#include <string>
#include <filesystem>
#include <fstream>
#include <algorithm>

/**
 * Runtime configuration loaded from RDR.EasyGambling.ini alongside the ASI module.
 *
 * Fields control overlay visibility, per-minigame enablement (Poker, Blackjack,
 * Liar's Dice), deck peeking, hand evaluation, folded player display, locale JSON
 * file (RDR.EasyGambling/lang/<Language>.json), theme JSON file
 * (RDR.EasyGambling/themes/<Theme>.json), virtual-key hotkeys, anchor corner,
 * scale multiplier (0.6..2.0), and screen edge margins.
 */
struct ModConfig {
    bool enabled = true;
    bool enablePoker = true;
    bool enableBlackjack = true;
    bool enableLiarsDice = true;
    bool enableFiveFingerFillet = true;
    bool enableHorseshoes = true;
    bool enableArmWrestling = true;
    bool showNextBoardCards = false;
    bool filletAutoPress = false;
    bool horseshoesAutoRelease = false;
    bool armWrestlingAutoWrestle = false;
    bool showHandStrength = true;
    bool showFoldedPlayers = true;
    bool showPotAndBoard = true;
    std::string language = "en_US";
    std::string theme = "neutral";
    int toggleKey = VK_F7;
    int peekDeckKey = 0;
    float scale = 1.0f;
    int marginX = 24;
    int marginY = 24;
    std::string anchor = "top-left";

    /**
     * Resolves the INI file path by replacing the ASI module extension with .ini.
     */
    static std::wstring getIniPath(HMODULE hModule) {
        wchar_t path[MAX_PATH] = {};
        GetModuleFileNameW(hModule, path, MAX_PATH);
        std::filesystem::path p(path);
        p.replace_extension(L".ini");
        return p.wstring();
    }

    /**
     * Writes a default RDR.EasyGambling.ini file to the given path.
     */
    static void writeDefaultIni(const std::wstring& iniPath) {
        std::ofstream f(iniPath, std::ios::out | std::ios::trunc);
        if (!f.is_open()) return;
        f << "; RDR.EasyGambling - Red Dead Redemption (PC) Gambling Minigames Overlay\n"
          << ";\n"
          << "; Hotkeys use Windows Virtual-Key codes (hex or decimal):\n"
          << ";   F5 = 0x74 (116), F6 = 0x75 (117), F7 = 0x76 (118), F8 = 0x77 (119), F9 = 0x78 (120)\n"
          << ";\n"
          << "[General]\n"
          << "Enabled=1\n"
          << "; Locale JSON file name without extension in RDR.EasyGambling\\lang\\ (e.g. en_US, pt_BR)\n"
          << "Language=en_US\n"
          << "; Theme JSON file name without extension in RDR.EasyGambling\\themes\\ (e.g. neutral, saloon)\n"
          << "Theme=neutral\n"
          << "; Show hand evaluation and comparison badges (1=on, 0=off)\n"
          << "ShowHandStrength=1\n"
          << "; Show folded opponents dimmed in the list (1=on, 0=off)\n"
          << "ShowFoldedPlayers=1\n"
          << "; Show Pot and community cards panel (1=on, 0=off)\n"
          << "ShowPotAndBoard=1\n"
          << "; Peek upcoming deck/shoe cards (can also toggle with F6)\n"
          << "ShowNextBoardCards=0\n"
          << "\n"
          << "[Games]\n"
          << "EnablePoker=1\n"
          << "EnableBlackjack=1\n"
          << "EnableLiarsDice=1\n"
          << "EnableFiveFingerFillet=1\n"
          << "EnableHorseshoes=1\n"
          << "EnableArmWrestling=1\n"
          << "\n"
          << "[Hotkeys]\n"
          << "; Universal F7 (0x76) toggles the overlay on/off while seated at a gambling table\n"
          << "ToggleKey=0x76\n"
          << "; In-game options use number keys (Poker: 1=Peek, 2=Shuffle; Blackjack/Horseshoes/Arm Wrestling: 1; Fillet: 5)\n"
          << "; Optional extra F-key alias for option 1 (0 = disabled)\n"
          << "PeekDeckKey=0\n"
          << "\n"
          << "[Overlay]\n"
          << "; Anchor: top-left, top-right, bottom-left, bottom-right\n"
          << "Anchor=top-left\n"
          << "; UI scale multiplier (0.6 to 2.0, auto-scales with resolution)\n"
          << "Scale=1.0\n"
          << "MarginX=24\n"
          << "MarginY=24\n";
    }

    /**
     * Parses a decimal or 0x-prefixed hexadecimal integer, returning fallback on error.
     */
    static int parseIntOrHex(const std::wstring& s, int fallback) {
        if (s.empty()) return fallback;
        try {
            return std::stoi(s, nullptr, 0);
        } catch (...) {
            return fallback;
        }
    }

    /**
     * Parses a floating-point string, returning fallback on error.
     */
    static float parseFloat(const std::wstring& s, float fallback) {
        if (s.empty()) return fallback;
        try {
            return std::stof(s);
        } catch (...) {
            return fallback;
        }
    }

    /**
     * Converts an ASCII wide string to narrow characters while preserving case.
     */
    static std::string toAscii(const std::wstring& ws) {
        std::string out;
        out.reserve(ws.size());
        for (wchar_t c : ws) {
            if (c < 128) out.push_back(static_cast<char>(c));
        }
        return out;
    }

    /**
     * Converts an ASCII wide string to lowercase narrow characters.
     */
    static std::string toLowerAscii(const std::wstring& ws) {
        std::string out;
        out.reserve(ws.size());
        for (wchar_t c : ws) {
            if (c >= L'A' && c <= L'Z') out.push_back(static_cast<char>(c - L'A' + L'a'));
            else if (c < 128) out.push_back(static_cast<char>(c));
        }
        return out;
    }

    /**
     * Loads configuration from disk, generating a default INI file if none exists.
     */
    void load(HMODULE hModule) {
        std::wstring iniPath = getIniPath(hModule);
        if (!std::filesystem::exists(iniPath)) {
            writeDefaultIni(iniPath);
        }

        auto getStr = [&](const wchar_t* sec, const wchar_t* key, const wchar_t* def) -> std::wstring {
            wchar_t buf[128] = {};
            GetPrivateProfileStringW(sec, key, def, buf, 128, iniPath.c_str());
            return std::wstring(buf);
        };

        enabled = GetPrivateProfileIntW(L"General", L"Enabled", 1, iniPath.c_str()) != 0;
        showHandStrength = GetPrivateProfileIntW(L"General", L"ShowHandStrength", 1, iniPath.c_str()) != 0;
        showFoldedPlayers = GetPrivateProfileIntW(L"General", L"ShowFoldedPlayers", 1, iniPath.c_str()) != 0;
        showPotAndBoard = GetPrivateProfileIntW(L"General", L"ShowPotAndBoard", 1, iniPath.c_str()) != 0;
        showNextBoardCards = GetPrivateProfileIntW(L"General", L"ShowNextBoardCards", 0, iniPath.c_str()) != 0;
        language = toAscii(getStr(L"General", L"Language", L"en_US"));
        theme = toAscii(getStr(L"General", L"Theme", L"neutral"));

        enablePoker = GetPrivateProfileIntW(L"Games", L"EnablePoker", 1, iniPath.c_str()) != 0;
        enableBlackjack = GetPrivateProfileIntW(L"Games", L"EnableBlackjack", 1, iniPath.c_str()) != 0;
        enableLiarsDice = GetPrivateProfileIntW(L"Games", L"EnableLiarsDice", 1, iniPath.c_str()) != 0;
        enableFiveFingerFillet = GetPrivateProfileIntW(L"Games", L"EnableFiveFingerFillet", 1, iniPath.c_str()) != 0;
        enableHorseshoes = GetPrivateProfileIntW(L"Games", L"EnableHorseshoes", 1, iniPath.c_str()) != 0;
        enableArmWrestling = GetPrivateProfileIntW(L"Games", L"EnableArmWrestling", 1, iniPath.c_str()) != 0;

        toggleKey = parseIntOrHex(getStr(L"Hotkeys", L"ToggleKey", L"0x76"), VK_F7);
        peekDeckKey = parseIntOrHex(getStr(L"Hotkeys", L"PeekDeckKey", L"0"), 0);

        anchor = toLowerAscii(getStr(L"Overlay", L"Anchor", L"top-left"));
        scale = std::clamp(parseFloat(getStr(L"Overlay", L"Scale", L"1.0"), 1.0f), 0.6f, 2.0f);
        marginX = std::clamp(static_cast<int>(GetPrivateProfileIntW(L"Overlay", L"MarginX", 24, iniPath.c_str())), 0, 1000);
        marginY = std::clamp(static_cast<int>(GetPrivateProfileIntW(L"Overlay", L"MarginY", 24, iniPath.c_str())), 0, 1000);
    }
};
