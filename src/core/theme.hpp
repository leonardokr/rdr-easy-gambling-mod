#pragma once

#include <windows.h>
#include <cstdint>
#include <string>

/**
 * 32-bit ARGB color value loaded from a JSON theme file.
 */
struct ThemeColor {
    uint8_t a = 255;
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
};

/**
 * Complete set of overlay palette colors parsed strictly from a JSON theme file.
 */
struct ThemePalette {
    ThemeColor panelBg;
    ThemeColor panelBorder;
    ThemeColor headerBg;
    ThemeColor headerBorder;
    ThemeColor boardBg;
    ThemeColor boardBorder;
    ThemeColor rowBg;
    ThemeColor rowBorder;
    ThemeColor rowTurnBg;
    ThemeColor rowTurnBorder;
    ThemeColor rowFoldedBg;
    ThemeColor textPrimary;
    ThemeColor textSecondary;
    ThemeColor textMuted;
    ThemeColor textAccent;
    ThemeColor cardBg;
    ThemeColor cardBorder;
    ThemeColor cardShadow;
    ThemeColor cardRed;
    ThemeColor cardBlack;
    ThemeColor cardPeekBg;
    ThemeColor cardPeekBorder;
    ThemeColor cardEmptyBg;
    ThemeColor cardEmptyBorder;
    ThemeColor badgeFoldedBg;
    ThemeColor badgeWinBg;
    ThemeColor badgeWinText;
    ThemeColor badgeLoseBg;
    ThemeColor badgeLoseText;
    ThemeColor badgeTieBg;
    ThemeColor badgeTieText;
    ThemeColor footerNeutralBg;
    ThemeColor footerNeutralBorder;
    ThemeColor footerWinBg;
    ThemeColor footerWinBorder;
    ThemeColor footerLoseBg;
    ThemeColor footerLoseBorder;
    ThemeColor footerTieBg;
    ThemeColor footerTieBorder;
};

/**
 * Strict JSON theme loader.
 *
 * Loads palette colors exclusively from <module_dir>/<module_stem>/themes/<name>.json.
 * Supports #RRGGBB, #AARRGGBB, rgb(r, g, b), and rgba(r, g, b, a) color formats.
 * No embedded fallback themes are used; missing files, missing keys, or invalid colors
 * fail explicitly with a diagnostic error message.
 */
class Theme {
public:
    /**
     * Loads <module_dir>/<module_stem>/themes/<themeName>.json.
     * Returns false and sets lastError() on invalid name, missing file, invalid JSON,
     * missing required color key, or malformed color value.
     */
    bool load(HMODULE hModule, const std::string& themeName);

    /**
     * Loads a theme palette directly from filePath.
     */
    bool loadFromFile(const std::wstring& filePath);

    /**
     * Parses a UTF-8 JSON theme string into palette().
     */
    bool parseJson(const std::string& utf8Content);

    /**
     * Parses a color string in #RRGGBB, #AARRGGBB, rgb(r,g,b), or rgba(r,g,b,a) format.
     */
    static bool parseColor(const std::string& raw, ThemeColor& outColor);

    /**
     * Resolves the themes directory path (<module_dir>/<module_stem>/themes).
     */
    static std::wstring getThemesDirectory(HMODULE hModule);

    /**
     * Returns true if a complete, valid theme palette is loaded.
     */
    bool isLoaded() const { return m_loaded; }

    /**
     * Returns the loaded theme palette.
     */
    const ThemePalette& palette() const { return m_palette; }

    /**
     * Returns the diagnostic error message from the most recent failed load/parse call.
     */
    const std::wstring& lastError() const { return m_lastError; }

private:
    ThemePalette m_palette{};
    std::wstring m_lastError;
    bool m_loaded = false;
};
