#pragma once

#include <windows.h>
#include <string>
#include <unordered_map>

/**
 * Strict JSON-backed internationalization loader.
 *
 * Loads translations exclusively from <module_dir>/<module_stem>/lang/<locale>.json.
 * No embedded translation tables or silent locale fallbacks are used; missing files,
 * invalid JSON, and missing keys are surfaced explicitly.
 */
class I18n {
public:
    /**
     * Loads <module_dir>/<module_stem>/lang/<locale>.json.
     * Returns false and populates lastError() if the locale name is invalid,
     * the file cannot be opened, or JSON parsing fails.
     */
    bool load(HMODULE hModule, const std::string& locale);

    /**
     * Loads translations directly from filePath.
     * Returns false and populates lastError() if the file cannot be read or parsed.
     */
    bool loadFromFile(const std::wstring& filePath);

    /**
     * Parses a UTF-8 JSON object of flat string key-value pairs into the dictionary.
     * Returns false and populates lastError() on syntax error.
     */
    bool parseJson(const std::string& utf8Content);

    /**
     * Returns true when a locale file was loaded successfully.
     */
    bool isLoaded() const { return m_loaded; }

    /**
     * Returns the diagnostic error message from the most recent failed load/parse call.
     */
    const std::wstring& lastError() const { return m_lastError; }

    /**
     * Looks up the localized wide string for key, returning "[MISSING: <key>]" if absent.
     */
    std::wstring get(const std::string& key) const;

    /**
     * Resolves the language directory path (<module_dir>/<module_stem>/lang).
     */
    static std::wstring getLangDirectory(HMODULE hModule);

private:
    std::unordered_map<std::string, std::wstring> m_strings;
    std::wstring m_lastError;
    bool m_loaded = false;
};
