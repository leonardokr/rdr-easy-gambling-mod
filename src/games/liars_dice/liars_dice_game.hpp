#pragma once

#include <string>
#include <vector>

#include "core/gambling_game.hpp"
#include "games/liars_dice/liars_dice_eval.hpp"

/**
 * Snapshot of a seated player's dice cup extracted from the active liarsdice script.
 */
struct LiarsDicePlayerInfo {
    int playerIndex = -1;
    int seatId = -1;
    int relSeat = 0;
    bool isHuman = false;
    bool isCurrentTurn = false;
    int numDice = 0;
    int dice[5] = {};
    std::wstring displayName;
};

/**
 * Snapshot of the active RDR1 Liar's Dice table state.
 */
struct LiarsDiceTableState {
    bool inLiarsDiceGame = false;
    int currentTurnSeat = -1;
    int bidQuantity = 0;
    int bidFace = 0;
    int lastBidderPlayerIndex = -1;

    bool hasHuman = false;
    LiarsDicePlayerInfo human;
    std::vector<LiarsDicePlayerInfo> opponents;
    LiarsDiceSummary summary;
};

/**
 * Liar's Dice minigame module (liarsdice) implementing IGamblingGame.
 *
 * Reveals every seated opponent's hidden dice cup, resolves localized NPC character
 * names through RdrEngine, aggregates exact per-face counts across the table, and
 * classifies the active bid as Bluff, Exact (Spot On), or True.
 */
class LiarsDiceGame final : public IGamblingGame {
public:
    bool isEnabled(const ModConfig& cfg) const override { return cfg.enableLiarsDice; }
    bool poll(const RdrEngine& engine) override;
    int primaryOptionKey() const override { return 0; }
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
    LiarsDiceTableState m_state;
};
