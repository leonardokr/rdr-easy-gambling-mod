#include "core/theme.hpp"
#include "core/json_flat.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <vector>
#include <cctype>
#include <algorithm>

namespace {

/**
 * Converts a UTF-8 byte sequence into a UTF-16 std::wstring.
 */
std::wstring utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), needed);
    return out;
}

/**
 * Trims leading and trailing ASCII whitespace from s.
 */
std::string trimAscii(const std::string& s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return s.substr(start, end - start);
}

/**
 * Parses two hexadecimal characters into an 8-bit channel value.
 */
bool parseHexByte(const std::string& s, size_t pos, uint8_t& out) {
    if (pos + 2 > s.size()) return false;
    auto hexVal = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
        if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
        return -1;
    };
    int hi = hexVal(s[pos]);
    int lo = hexVal(s[pos + 1]);
    if (hi < 0 || lo < 0) return false;
    out = static_cast<uint8_t>((hi << 4) | lo);
    return true;
}

/**
 * Parses an integer channel token strictly in the range [0, 255].
 */
bool parseChannelInt(const std::string& token, uint8_t& out) {
    std::string t = trimAscii(token);
    if (t.empty()) return false;
    for (char c : t) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
    }
    try {
        int v = std::stoi(t);
        if (v < 0 || v > 255) return false;
        out = static_cast<uint8_t>(v);
        return true;
    } catch (...) {
        return false;
    }
}

/**
 * Validates that a theme identifier is non-empty and contains only safe filename characters.
 */
bool isValidThemeName(const std::string& name) {
    if (name.empty()) return false;
    for (char c : name) {
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-') {
            return false;
        }
    }
    return true;
}

/**
 * Descriptor binding a required JSON color key to a ThemePalette member pointer.
 */
struct ColorFieldBinding {
    const char* key;
    ThemeColor ThemePalette::* member;
};

/**
 * Full table of required color keys in a theme JSON file.
 */
const ColorFieldBinding kThemeFields[] = {
    { "panel.bg",              &ThemePalette::panelBg },
    { "panel.border",          &ThemePalette::panelBorder },
    { "header.bg",             &ThemePalette::headerBg },
    { "header.border",         &ThemePalette::headerBorder },
    { "board.bg",              &ThemePalette::boardBg },
    { "board.border",          &ThemePalette::boardBorder },
    { "row.bg",                &ThemePalette::rowBg },
    { "row.border",            &ThemePalette::rowBorder },
    { "row.turn_bg",           &ThemePalette::rowTurnBg },
    { "row.turn_border",       &ThemePalette::rowTurnBorder },
    { "row.folded_bg",         &ThemePalette::rowFoldedBg },
    { "text.primary",          &ThemePalette::textPrimary },
    { "text.secondary",        &ThemePalette::textSecondary },
    { "text.muted",            &ThemePalette::textMuted },
    { "text.accent",           &ThemePalette::textAccent },
    { "card.bg",               &ThemePalette::cardBg },
    { "card.border",           &ThemePalette::cardBorder },
    { "card.shadow",           &ThemePalette::cardShadow },
    { "card.red",              &ThemePalette::cardRed },
    { "card.black",            &ThemePalette::cardBlack },
    { "card.peek_bg",          &ThemePalette::cardPeekBg },
    { "card.peek_border",      &ThemePalette::cardPeekBorder },
    { "card.empty_bg",         &ThemePalette::cardEmptyBg },
    { "card.empty_border",     &ThemePalette::cardEmptyBorder },
    { "badge.folded_bg",       &ThemePalette::badgeFoldedBg },
    { "badge.win_bg",          &ThemePalette::badgeWinBg },
    { "badge.win_text",        &ThemePalette::badgeWinText },
    { "badge.lose_bg",         &ThemePalette::badgeLoseBg },
    { "badge.lose_text",       &ThemePalette::badgeLoseText },
    { "badge.tie_bg",          &ThemePalette::badgeTieBg },
    { "badge.tie_text",        &ThemePalette::badgeTieText },
    { "footer.neutral_bg",     &ThemePalette::footerNeutralBg },
    { "footer.neutral_border", &ThemePalette::footerNeutralBorder },
    { "footer.win_bg",         &ThemePalette::footerWinBg },
    { "footer.win_border",     &ThemePalette::footerWinBorder },
    { "footer.lose_bg",        &ThemePalette::footerLoseBg },
    { "footer.lose_border",    &ThemePalette::footerLoseBorder },
    { "footer.tie_bg",         &ThemePalette::footerTieBg },
    { "footer.tie_border",     &ThemePalette::footerTieBorder },
};

}

std::wstring Theme::getThemesDirectory(HMODULE hModule) {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(hModule, path, MAX_PATH);
    std::filesystem::path p(path);
    std::filesystem::path folder = p.parent_path() / p.stem() / L"themes";
    return folder.wstring();
}

bool Theme::parseColor(const std::string& raw, ThemeColor& outColor) {
    std::string s = trimAscii(raw);
    if (s.empty()) return false;

    if (s[0] == '#') {
        if (s.size() == 7) {
            uint8_t r = 0, g = 0, b = 0;
            if (!parseHexByte(s, 1, r) || !parseHexByte(s, 3, g) || !parseHexByte(s, 5, b)) return false;
            outColor = ThemeColor{ 255, r, g, b };
            return true;
        }
        if (s.size() == 9) {
            uint8_t a = 0, r = 0, g = 0, b = 0;
            if (!parseHexByte(s, 1, a) || !parseHexByte(s, 3, r) || !parseHexByte(s, 5, g) || !parseHexByte(s, 7, b)) {
                return false;
            }
            outColor = ThemeColor{ a, r, g, b };
            return true;
        }
        return false;
    }

    std::string lower = s;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    bool isRgba = lower.rfind("rgba(", 0) == 0;
    bool isRgb  = !isRgba && lower.rfind("rgb(", 0) == 0;
    if ((!isRgb && !isRgba) || s.back() != ')') return false;

    size_t openPos = isRgba ? 5 : 4;
    std::string inner = s.substr(openPos, s.size() - openPos - 1);

    std::vector<std::string> parts;
    std::stringstream ss(inner);
    std::string item;
    while (std::getline(ss, item, ',')) {
        parts.push_back(item);
    }

    if (isRgb && parts.size() == 3) {
        uint8_t r = 0, g = 0, b = 0;
        if (!parseChannelInt(parts[0], r) || !parseChannelInt(parts[1], g) || !parseChannelInt(parts[2], b)) {
            return false;
        }
        outColor = ThemeColor{ 255, r, g, b };
        return true;
    }

    if (isRgba && parts.size() == 4) {
        uint8_t r = 0, g = 0, b = 0, a = 255;
        if (!parseChannelInt(parts[0], r) || !parseChannelInt(parts[1], g) || !parseChannelInt(parts[2], b)) {
            return false;
        }
        std::string aTok = trimAscii(parts[3]);
        if (aTok.find('.') != std::string::npos) {
            try {
                float af = std::stof(aTok);
                if (af < 0.0f || af > 1.0f) return false;
                a = static_cast<uint8_t>(std::clamp(static_cast<int>(af * 255.0f + 0.5f), 0, 255));
            } catch (...) {
                return false;
            }
        } else {
            if (!parseChannelInt(aTok, a)) return false;
        }
        outColor = ThemeColor{ a, r, g, b };
        return true;
    }

    return false;
}

bool Theme::parseJson(const std::string& utf8Content) {
    m_palette = ThemePalette{};
    m_loaded = false;
    m_lastError.clear();

    std::unordered_map<std::string, std::string> raw;
    std::string err;
    if (!JsonFlat::parseObject(utf8Content, raw, err)) {
        m_lastError = utf8ToWide(err);
        return false;
    }

    for (const auto& field : kThemeFields) {
        auto it = raw.find(field.key);
        if (it == raw.end()) {
            m_lastError = L"Theme missing required color key: '" + utf8ToWide(field.key) + L"'.";
            return false;
        }
        ThemeColor parsed{};
        if (!parseColor(it->second, parsed)) {
            m_lastError = L"Invalid color for '" + utf8ToWide(field.key) + L"': '" + utf8ToWide(it->second) + L"'.";
            return false;
        }
        m_palette.*(field.member) = parsed;
    }

    m_loaded = true;
    return true;
}

bool Theme::loadFromFile(const std::wstring& filePath) {
    m_palette = ThemePalette{};
    m_loaded = false;
    m_lastError.clear();

    std::ifstream in(filePath, std::ios::in | std::ios::binary);
    if (!in.is_open()) {
        m_lastError = L"Theme file not found: " + filePath;
        return false;
    }

    std::ostringstream ss;
    ss << in.rdbuf();
    if (!parseJson(ss.str())) {
        m_lastError = filePath + L" - " + m_lastError;
        return false;
    }
    return true;
}

bool Theme::load(HMODULE hModule, const std::string& themeName) {
    m_palette = ThemePalette{};
    m_loaded = false;
    m_lastError.clear();

    if (!isValidThemeName(themeName)) {
        m_lastError = L"Invalid Theme value in INI: '" + utf8ToWide(themeName) + L"'.";
        return false;
    }

    std::filesystem::path target = std::filesystem::path(getThemesDirectory(hModule))
                                 / (utf8ToWide(themeName) + L".json");
    return loadFromFile(target.wstring());
}
