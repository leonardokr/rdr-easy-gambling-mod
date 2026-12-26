#pragma once

/**
 * Standard playing card representation shared across card minigames (Poker and Blackjack).
 *
 * Rank values: 0=2, 1=3, ..., 8=10, 9=J, 10=Q, 11=K, 12=A.
 * Suit values: 0=Clubs, 1=Diamonds, 2=Hearts, 3=Spades.
 */
struct PlayingCard {
    int rank = -1;
    int suit = -1;

    /**
     * Returns true if rank is in [0, 12] and suit is in [0, 3].
     */
    bool isValid() const {
        return rank >= 0 && rank <= 12 && suit >= 0 && suit <= 3;
    }

    /**
     * Returns the display string for the card rank ("2" through "A", or "?").
     */
    const wchar_t* rankStr() const {
        static const wchar_t* kRanks[13] = {
            L"2", L"3", L"4", L"5", L"6", L"7", L"8", L"9", L"10", L"J", L"Q", L"K", L"A"
        };
        return (rank >= 0 && rank < 13) ? kRanks[rank] : L"?";
    }

    /**
     * Returns true for red suits (Diamonds or Hearts).
     */
    bool isRed() const {
        return suit == 1 || suit == 2;
    }
};
