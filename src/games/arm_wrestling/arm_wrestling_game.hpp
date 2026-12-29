#pragma once

#include <cstdint>
#include <string>

#include "core/gambling_game.hpp"
#include "games/arm_wrestling/arm_wrestling_eval.hpp"

/**
 * Arm Wrestling minigame module: reads RDR1's active arm wrestling script thread,
 * renders live arm progress, player vs opponent stamina, and opponent strain phase,
 * and optionally drives device-agnostic Hold/Push Auto-Wrestle via F6.
 */
class ArmWrestlingGame : public IGamblingGame {
public:
    bool isEnabled(const ModConfig& cfg) const override;
    bool poll(const RdrEngine& engine) override;
    int preferredPollIntervalMs() const override { return 16; }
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
    ArmWrestlingState m_state;
    std::wstring m_wrestleLabel = L"LMB";
    uint64_t m_lastPulseMs = 0;
    bool m_wasHolding = false;
    bool m_slamToggle = false;
    bool m_rechargingStamina = false;
};
