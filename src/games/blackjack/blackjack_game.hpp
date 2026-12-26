#pragma once

#include <array>

#include "core/card.hpp"
#include "core/gambling_game.hpp"
#include "games/blackjack/blackjack_eval.hpp"

/**
 * Single Blackjack hand (main or split) holding up to 10 dealt cards, its bet,
 * and its evaluated point total.
 */
struct BlackjackHand {
    int numCards = 0;
    int bet = 0;
    PlayingCard cards[10];
    BlackjackHandEval eval;
};

/**
 * Snapshot of the active RDR1 Blackjack table state extracted from blackjack01.
 *
 * dealerHand includes both the face-down hole card (index 0) and face-up cards.
 * playerHands[0] is the primary hand; playerHands[1] is populated when split.
 * nextDeckCards holds up to 5 upcoming cards in deck order starting at deckNextIdx.
 */
struct BlackjackTableState {
    bool inBlackjackGame = false;
    bool isHumanTurn = false;
    int activeHandIndex = 0;
    int humanChips = 0;
    int dealerChips = 0;
    int deckNextIdx = 0;

    BlackjackHand dealerHand;
    BlackjackHand playerHands[2];

    int nextDeckCount = 0;
    PlayingCard nextDeckCards[5];
};

/**
 * Blackjack minigame module (blackjack01) implementing IGamblingGame.
 *
 * Reveals the dealer's hidden hole card, evaluates hard/soft hand totals for the
 * dealer and player (including split hands), previews upcoming deck cards with F6
 * including exact next-Hit projections, and renders a fixed-layout overlay panel.
 */
class BlackjackGame final : public IGamblingGame {
public:
    bool isEnabled(const ModConfig& cfg) const override { return cfg.enableBlackjack; }
    bool poll(const RdrEngine& engine) override;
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
    BlackjackTableState m_state;
};
