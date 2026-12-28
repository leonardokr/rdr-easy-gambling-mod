#pragma once

#include <cstdint>
#include <string>

#include "core/gambling_game.hpp"
#include "games/horseshoes/horseshoes_eval.hpp"

/**
 * Horseshoes minigame module: reads RDR1's active horseshoes script thread,
 * renders a precision stake-alignment level and enlarged Ringer release meter,
 * and optionally triggers device-agnostic Auto-Release on the Ringer sweet spot via F6.
 */
class HorseshoesGame : public IGamblingGame {
public:
    bool isEnabled(const ModConfig& cfg) const override;
    bool poll(const RdrEngine& engine) override;
    int preferredPollIntervalMs() const override { return 4; }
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
    HorseshoesState m_state;
    std::wstring m_releaseLabel = L"SPC";
    bool m_prevSwinging = false;
    float m_prevSwingPower = 0.0f;
    bool m_armedByBackswing = false;
    bool m_releasedThisSwing = false;
};
