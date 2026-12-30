#pragma once

#include <cstdint>
#include "core/card.hpp"

/**
 * Alias preserving PokerCard naming over the shared PlayingCard struct.
 */
using PokerCard = PlayingCard;

/**
 * Standard Texas Hold'em hand categories ordered from weakest to strongest.
 */
enum class HandCategory : int {
    None = -1,
    HighCard = 0,
    OnePair = 1,
    TwoPair = 2,
    ThreeOfAKind = 3,
    Straight = 4,
    Flush = 5,
    FullHouse = 6,
    FourOfAKind = 7,
    StraightFlush = 8,
    RoyalFlush = 9
};

/**
 * Evaluated poker hand result with a directly comparable packed score.
 */
struct HandEval {
    HandCategory category = HandCategory::None;
    uint32_t score = 0;

    /**
     * Returns the i18n translation key corresponding to the evaluated hand category.
     */
    const char* translationKey() const {
        switch (category) {
            case HandCategory::HighCard:      return "poker.hand.high_card";
            case HandCategory::OnePair:       return "poker.hand.one_pair";
            case HandCategory::TwoPair:       return "poker.hand.two_pair";
            case HandCategory::ThreeOfAKind:  return "poker.hand.three_of_a_kind";
            case HandCategory::Straight:      return "poker.hand.straight";
            case HandCategory::Flush:         return "poker.hand.flush";
            case HandCategory::FullHouse:     return "poker.hand.full_house";
            case HandCategory::FourOfAKind:   return "poker.hand.four_of_a_kind";
            case HandCategory::StraightFlush: return "poker.hand.straight_flush";
            case HandCategory::RoyalFlush:    return "poker.hand.royal_flush";
            default:                          return "";
        }
    }
};

namespace PokerEval {

/**
 * Packs a hand category and up to five tiebreaker ranks into a single comparable 32-bit score.
 */
inline uint32_t packScore(HandCategory cat, int r0, int r1 = 0, int r2 = 0, int r3 = 0, int r4 = 0) {
    return (static_cast<uint32_t>(cat) << 20)
         | (static_cast<uint32_t>(r0 & 0xF) << 16)
         | (static_cast<uint32_t>(r1 & 0xF) << 12)
         | (static_cast<uint32_t>(r2 & 0xF) << 8)
         | (static_cast<uint32_t>(r3 & 0xF) << 4)
         | (static_cast<uint32_t>(r4 & 0xF));
}

/**
 * Returns the highest rank of any 5-card straight present in rankMask (bits 0..12 for 2..A),
 * returning 3 (rank '5') for an A-2-3-4-5 wheel straight or -1 if no straight exists.
 */
inline int highestStraight(uint32_t rankMask) {
    for (int top = 12; top >= 4; --top) {
        uint32_t need = 0x1Fu << (top - 4);
        if ((rankMask & need) == need) return top;
    }
    const uint32_t wheel = (1u << 12) | 0x0Fu;
    if ((rankMask & wheel) == wheel) return 3;
    return -1;
}

/**
 * Evaluates the strongest Texas Hold'em hand formed from 2 to 7 cards,
 * including pre-flop 2-card hands and full 7-card river boards.
 */
inline HandEval evaluate(const PokerCard* cards, int count) {
    HandEval out;
    if (!cards || count <= 0) return out;

    int rankCount[13] = {};
    int suitCount[4] = {};
    uint32_t suitMask[4] = {};
    uint32_t allMask = 0;

    int valid = 0;
    for (int i = 0; i < count; ++i) {
        if (!cards[i].isValid()) continue;
        int r = cards[i].rank;
        int s = cards[i].suit;
        rankCount[r]++;
        suitCount[s]++;
        suitMask[s] |= (1u << r);
        allMask |= (1u << r);
        valid++;
    }
    if (valid < 2) return out;

    for (int s = 0; s < 4; ++s) {
        if (suitCount[s] >= 5) {
            int sfTop = highestStraight(suitMask[s]);
            if (sfTop >= 0) {
                if (sfTop == 12) {
                    out.category = HandCategory::RoyalFlush;
                    out.score = packScore(HandCategory::RoyalFlush, 12);
                } else {
                    out.category = HandCategory::StraightFlush;
                    out.score = packScore(HandCategory::StraightFlush, sfTop);
                }
                return out;
            }
        }
    }

    int quads = -1;
    int trips[2] = {-1, -1};
    int nTrips = 0;
    int pairs[3] = {-1, -1, -1};
    int nPairs = 0;
    int singles[7] = {};
    int nSingles = 0;

    for (int r = 12; r >= 0; --r) {
        if (rankCount[r] == 4) quads = r;
        else if (rankCount[r] == 3 && nTrips < 2) trips[nTrips++] = r;
        else if (rankCount[r] == 2 && nPairs < 3) pairs[nPairs++] = r;
        else if (rankCount[r] == 1 && nSingles < 7) singles[nSingles++] = r;
    }

    if (quads >= 0) {
        int kicker = 0;
        for (int r = 12; r >= 0; --r) {
            if (r != quads && rankCount[r] > 0) {
                kicker = r;
                break;
            }
        }
        out.category = HandCategory::FourOfAKind;
        out.score = packScore(HandCategory::FourOfAKind, quads, kicker);
        return out;
    }

    if (nTrips >= 1 && (nPairs >= 1 || nTrips >= 2)) {
        int tripRank = trips[0];
        int pairRank = (nTrips >= 2) ? trips[1] : pairs[0];
        out.category = HandCategory::FullHouse;
        out.score = packScore(HandCategory::FullHouse, tripRank, pairRank);
        return out;
    }

    for (int s = 0; s < 4; ++s) {
        if (suitCount[s] >= 5) {
            int top5[5] = {};
            int idx = 0;
            for (int r = 12; r >= 0 && idx < 5; --r) {
                if (suitMask[s] & (1u << r)) top5[idx++] = r;
            }
            out.category = HandCategory::Flush;
            out.score = packScore(HandCategory::Flush, top5[0], top5[1], top5[2], top5[3], top5[4]);
            return out;
        }
    }

    if (valid >= 5) {
        int stTop = highestStraight(allMask);
        if (stTop >= 0) {
            out.category = HandCategory::Straight;
            out.score = packScore(HandCategory::Straight, stTop);
            return out;
        }
    }

    if (nTrips >= 1) {
        int k0 = (nSingles >= 1) ? singles[0] : 0;
        int k1 = (nSingles >= 2) ? singles[1] : 0;
        out.category = HandCategory::ThreeOfAKind;
        out.score = packScore(HandCategory::ThreeOfAKind, trips[0], k0, k1);
        return out;
    }

    if (nPairs >= 2) {
        int kicker = 0;
        for (int r = 12; r >= 0; --r) {
            if (r != pairs[0] && r != pairs[1] && rankCount[r] > 0) {
                kicker = r;
                break;
            }
        }
        out.category = HandCategory::TwoPair;
        out.score = packScore(HandCategory::TwoPair, pairs[0], pairs[1], kicker);
        return out;
    }

    if (nPairs == 1) {
        int k0 = (nSingles >= 1) ? singles[0] : 0;
        int k1 = (nSingles >= 2) ? singles[1] : 0;
        int k2 = (nSingles >= 3) ? singles[2] : 0;
        out.category = HandCategory::OnePair;
        out.score = packScore(HandCategory::OnePair, pairs[0], k0, k1, k2);
        return out;
    }

    int k[5] = {};
    for (int i = 0; i < 5 && i < nSingles; ++i) k[i] = singles[i];
    out.category = HandCategory::HighCard;
    out.score = packScore(HandCategory::HighCard, k[0], k[1], k[2], k[3], k[4]);
    return out;
}

/**
 * Performs an in-place Fisher-Yates shuffle exclusively over the undealt tail
 * deckSlots[2*deckNextIdx .. 103] of a 52-card RDR1 poker01 deck array.
 * Leaves already-dealt cards [0 .. deckNextIdx-1] untouched and verifies every
 * undealt card is valid before permuting. Uses trivial arithmetic so it is safe
 * inside SEH __try blocks.
 */
inline bool shuffleRemainingDeck(int32_t* deckSlots, int deckNextIdx, uint64_t seed) {
    if (!deckSlots || deckNextIdx < 0 || deckNextIdx > 50) return false;
    for (int i = deckNextIdx; i < 52; ++i) {
        PokerCard c{ deckSlots[2 * i], deckSlots[2 * i + 1] };
        if (!c.isValid()) return false;
    }

    uint64_t state = seed ^ 0x9E3779B97F4A7C15ULL;
    auto nextRand = [&state]() -> uint64_t {
        state += 0x9E3779B97F4A7C15ULL;
        uint64_t z = state;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    };

    for (int i = 51; i > deckNextIdx; --i) {
        int span = (i - deckNextIdx) + 1;
        int j = deckNextIdx + static_cast<int>(nextRand() % static_cast<uint64_t>(span));
        if (j != i) {
            int32_t tr = deckSlots[2 * i];
            int32_t ts = deckSlots[2 * i + 1];
            deckSlots[2 * i]     = deckSlots[2 * j];
            deckSlots[2 * i + 1] = deckSlots[2 * j + 1];
            deckSlots[2 * j]     = tr;
            deckSlots[2 * j + 1] = ts;
        }
    }
    return true;
}

}
