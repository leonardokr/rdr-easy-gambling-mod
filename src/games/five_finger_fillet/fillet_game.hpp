#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "core/gambling_game.hpp"
#include "games/five_finger_fillet/fillet_eval.hpp"

/**
 * Five Finger Fillet minigame module: reads RDR1's active fillet script thread,
 * renders a live key-sequence teleprompter using the player's active keyboard/controller
 * bindings, and optionally triggers device-agnostic assisted rhythm presses via F6.
 */
class FiveFingerFilletGame : public IGamblingGame {
public:
    bool isEnabled(const ModConfig& cfg) const override;
    bool poll(const RdrEngine& engine) override;
    int preferredPollIntervalMs() const override { return 16; }
    int primaryOptionKey() const override { return '5'; }
    void onSecondaryHotkey(ModConfig& cfg) override;
    void tickAssist(const ModConfig& cfg, bool isGameFocused, RdrEngine& engine) override;
    uint64_t stateHash(const ModConfig& cfg) const override;
    void measurePanel(float scale, const ModConfig& cfg, float& outW, float& outH) const override;
    void render(
        Gdiplus::Graphics& g,
        float panelW,
        float panelH,
        float scale,
        const ModConfig& cfg,
        const I18n& i18n,
        const Theme& theme) const override;

private:
    static GameAction actionForButton(FilletButton btn);
    std::wstring labelForButton(FilletButton btn) const;

    FilletState m_state;
    std::array<std::wstring, 4> m_keyLabels{ L"1", L"2", L"3", L"4" };
    int m_rawStep = 0;
    int m_observedAbsStep = -1;
    uint64_t m_stepEnteredTickMs = 0;
    int m_lastPressedAbsoluteStep = -1;
    uint64_t m_lastPressTickMs = 0;
};
