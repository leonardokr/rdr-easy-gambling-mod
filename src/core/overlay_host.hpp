#pragma once

#include <windows.h>
#include <cstdint>

#include "core/config.hpp"
#include "core/i18n.hpp"
#include "core/theme.hpp"
#include "core/gambling_game.hpp"

/**
 * Click-through per-pixel-alpha layered GDI+ overlay host shared across all
 * gambling minigame modules.
 *
 * Tracks RDR.exe focus and window bounds, renders diagnostic configuration errors
 * when locale or theme JSON loading fails, and delegates active minigame layout
 * and rendering to the currently active IGamblingGame instance.
 */
class OverlayHost {
public:
    OverlayHost() = default;
    ~OverlayHost();

    /**
     * Initializes GDI+ and creates the hidden layered topmost overlay window.
     */
    bool init();

    /**
     * Destroys the overlay window and shuts down GDI+.
     */
    void shutdown();

    /**
     * Pumps window messages, tracks RDR.exe focus and bounds, and redraws the
     * active minigame whenever its state or the host window geometry changes.
     */
    void tick(
        const IGamblingGame* activeGame,
        const ModConfig& cfg,
        const I18n& i18n,
        const Theme& theme,
        bool forceRedraw = false);

    /**
     * Hides the overlay window if it is currently visible.
     */
    void hide();

private:
    HWND m_hwnd = nullptr;
    ULONG_PTR m_gdiplusToken = 0;
    bool m_visible = false;
    RECT m_lastGameRect = {};
    uint64_t m_lastStateHash = 0;
    int m_lastWidth = 0;
    int m_lastHeight = 0;

    /**
     * Locates the largest visible non-layered main window belonging to the current process.
     */
    HWND findGameWindow() const;

    /**
     * Renders either the active game or the configuration error banner into a
     * 32-bit ARGB DIB and submits it via UpdateLayeredWindow.
     */
    void renderToLayeredWindow(
        const IGamblingGame& activeGame,
        const ModConfig& cfg,
        const I18n& i18n,
        const Theme& theme,
        const RECT& gameRect);

    /**
     * Computes a combined 64-bit hash covering the active module, shared config,
     * and the module's own state hash.
     */
    uint64_t computeCombinedHash(const IGamblingGame& activeGame, const ModConfig& cfg) const;
};
