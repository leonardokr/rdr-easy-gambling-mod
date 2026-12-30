#pragma once

#include <string>
#include <vector>

#include "core/gambling_game.hpp"
#include "games/poker/poker_eval.hpp"

/**
 * Snapshot of a seated player's state extracted from the active poker01 script.
 *
 * displayName holds the localized NPC character name resolved from RDR1's in-memory
 * StringTable via the actor enum key. relSeat is the clockwise seat offset from the
 * human player (0=self, 1..5=opponents). eval and vsHuman reflect the current dealt
 * board; projectedEval and projectedVsHuman reflect the final 5-card river board
 * using the remaining undealt cards from the shuffled deck.
 */
struct PokerPlayerInfo {
    int playerIndex = -1;
    int seatId = -1;
    int relSeat = 0;
    bool isHuman = false;
    bool isCurrentTurn = false;
    bool hasFolded = false;
    int chips = 0;
    int currentBet = 0;
    int totalInPot = 0;
    int numCards = 0;
    std::wstring displayName;
    PokerCard holeCards[2];
    HandEval eval;
    int vsHuman = 0;
    HandEval projectedEval;
    int projectedVsHuman = 0;
};

/**
 * Snapshot of the active RDR1 Poker table state.
 *
 * bettingRound uses 0=Pre-Flop, 1=Flop, 2=Turn, 3=River.
 * nextBoardCards holds the remaining undealt community cards in deck order.
 * opponents is sorted clockwise starting to the left of the human player.
 */
struct PokerTableState {
    bool inPokerGame = false;
    int bettingRound = 0;
    int pot = 0;
    int currentTurnSeat = -1;
    int boardCount = 0;
    PokerCard boardCards[5];
    int nextBoardCount = 0;
    PokerCard nextBoardCards[5];

    bool hasHuman = false;
    PokerPlayerInfo human;
    std::vector<PokerPlayerInfo> opponents;
};

/**
 * Poker minigame module (poker01) implementing IGamblingGame.
 *
 * Reads seated opponents, hole cards, board, shuffled deck, and localized NPC names
 * through RdrEngine, evaluates current and projected River hands, and renders the
 * Poker overlay panel.
 */
class PokerGame final : public IGamblingGame {
public:
    bool isEnabled(const ModConfig& cfg) const override { return cfg.enablePoker; }
    bool poll(const RdrEngine& engine) override;
    int secondaryOptionKey() const override { return '2'; }
    bool onTertiaryHotkey(ModConfig& cfg, const RdrEngine& engine) override;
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
    PokerTableState m_state;

    /**
     * Collects pointers to opponents visible under the current ModConfig flags.
     */
    std::vector<const PokerPlayerInfo*> collectVisibleOpponents(const ModConfig& cfg) const;
};
