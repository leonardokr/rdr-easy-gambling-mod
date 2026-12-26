#pragma once

#include "core/card.hpp"

/**
 * Evaluated Blackjack hand total including soft-Ace, Bust, and natural Blackjack flags.
 */
struct BlackjackHandEval {
    int total = 0;
    int cardCount = 0;
    bool isSoft = false;
    bool isBust = false;
    bool isNaturalBlackjack = false;
};

/**
 * Pure Blackjack hand evaluation utilities supporting soft Aces (1 or 11),
 * natural 21 detection, and single-card Hit projection.
 */
namespace BlackjackEval {

/**
 * Returns the base Blackjack point value of a PlayingCard (2..10, J/Q/K=10, A=11).
 */
inline int cardValue(const PlayingCard& card) {
    if (!card.isValid()) return 0;
    if (card.rank <= 8) return card.rank + 2;
    if (card.rank <= 11) return 10;
    return 11;
}

/**
 * Evaluates a Blackjack hand of up to count cards, converting Aces from 11 to 1
 * as needed to avoid busting.
 */
inline BlackjackHandEval evaluate(const PlayingCard* cards, int count) {
    BlackjackHandEval out;
    if (!cards || count <= 0) return out;

    int sum = 0;
    int acesAsEleven = 0;
    int valid = 0;

    for (int i = 0; i < count; ++i) {
        if (!cards[i].isValid()) continue;
        int v = cardValue(cards[i]);
        sum += v;
        if (cards[i].rank == 12) {
            acesAsEleven++;
        }
        valid++;
    }

    while (sum > 21 && acesAsEleven > 0) {
        sum -= 10;
        acesAsEleven--;
    }

    out.total = sum;
    out.cardCount = valid;
    out.isSoft = (acesAsEleven > 0 && sum <= 21);
    out.isBust = (sum > 21);
    out.isNaturalBlackjack = (valid == 2 && sum == 21);
    return out;
}

/**
 * Projects the hand evaluation that results from drawing nextCard onto an existing hand.
 */
inline BlackjackHandEval evaluateWithHit(const PlayingCard* cards, int count, const PlayingCard& nextCard) {
    PlayingCard tmp[12];
    int n = 0;
    for (int i = 0; i < count && n < 11; ++i) {
        if (cards[i].isValid()) {
            tmp[n++] = cards[i];
        }
    }
    if (nextCard.isValid()) {
        tmp[n++] = nextCard;
    }
    return evaluate(tmp, n);
}

}
