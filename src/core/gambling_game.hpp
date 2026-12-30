#pragma once

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <cstdint>

#include "core/config.hpp"
#include "core/i18n.hpp"
#include "core/theme.hpp"
#include "core/rdr_engine.hpp"

/**
 * Polymorphic interface implemented by each RDR1 gambling minigame overlay module
 * (Poker, Blackjack, Liar's Dice).
 */
class IGamblingGame {
public:
    virtual ~IGamblingGame() = default;

    /**
     * Returns true if this minigame is enabled in ModConfig.
     */
    virtual bool isEnabled(const ModConfig& cfg) const = 0;

    /**
     * Polls the RAGE engine for this minigame's active script thread and updates
     * internal snapshot state. Returns true while the player is actively seated.
     */
    virtual bool poll(const RdrEngine& engine) = 0;

    /**
     * Preferred worker-thread polling interval in milliseconds while this game is active.
     */
    virtual int preferredPollIntervalMs() const { return 50; }

    /**
     * Virtual-key code for the primary in-game option hotkey ('1' by default, '5' in Fillet).
     */
    virtual int primaryOptionKey() const { return '1'; }

    /**
     * Optional virtual-key code for a second in-game action hotkey ('2' in Poker for shuffle).
     */
    virtual int secondaryOptionKey() const { return 0; }

    /**
     * Handles the primary in-game option hotkey while this minigame is active.
     */
    virtual void onSecondaryHotkey(ModConfig& cfg) {
        cfg.showNextBoardCards = !cfg.showNextBoardCards;
    }

    /**
     * Handles the optional second in-game action hotkey (e.g. shuffling remaining Poker deck).
     * Returns true if state changed and should be re-polled immediately.
     */
    virtual bool onTertiaryHotkey(ModConfig& cfg, const RdrEngine& engine) {
        (void)cfg;
        (void)engine;
        return false;
    }

    /**
     * Optional high-frequency assist hook invoked after poll() while the game window is focused.
     */
    virtual void tickAssist(const ModConfig& cfg, bool isGameFocused, RdrEngine& engine) {
        (void)cfg;
        (void)isGameFocused;
        (void)engine;
    }

    /**
     * Computes a 64-bit hash of the visible game state and relevant config toggles
     * so OverlayHost only redraws when visible content changes.
     */
    virtual uint64_t stateHash(const ModConfig& cfg) const = 0;

    /**
     * Computes the desired overlay panel dimensions in pixels for the given UI scale.
     */
    virtual void measurePanel(float scale, const ModConfig& cfg, float& outW, float& outH) const = 0;

    /**
     * Renders the complete minigame panel onto g using the loaded locale and theme.
     */
    virtual void render(
        Gdiplus::Graphics& g,
        float panelW,
        float panelH,
        float scale,
        const ModConfig& cfg,
        const I18n& i18n,
        const Theme& theme) const = 0;
};
