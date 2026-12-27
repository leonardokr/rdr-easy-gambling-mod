#pragma once

#include <algorithm>
#include <array>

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
 * Legal actions in RDR1 Blackjack (values match blackjack01's 0x13038 strategy table).
 */
enum class BlackjackAction : int {
    Hit = 0,
    Split = 1,
    Double = 2,
    Stand = 3
};

/**
 * High-level net outcome category for the human player's hand(s) under simulated play.
 */
enum class BlackjackOutcome : int {
    None = 0,
    Win = 1,
    Push = 2,
    Lose = 3
};

/**
 * Compact representation of a single seat's hands used by the full-table simulator.
 */
struct BlackjackSimSeat {
    bool occupied = false;
    bool participating = false;
    int chips = 0;
    int numActiveHands = 0;
    int curHandIdx = 0;
    int numCards[2] = { 0, 0 };
    int bet[2] = { 0, 0 };
    PlayingCard cards[2][10];
};

/**
 * Complete snapshot input to the exact RDR1 blackjack01 deterministic table simulator.
 */
struct BlackjackSimInput {
    int gamePhase = 0;
    int firstSeat = 0;
    int curSeat = 0;
    int humanSeat = 0;
    int minBet = 2;
    int deckNextIdx = 0;
    PlayingCard deck[52];

    int dealerNumCards = 0;
    PlayingCard dealerCards[10];

    BlackjackSimSeat seats[3];
};

/**
 * Result of simulating the entire Blackjack table (initial deal, NPCs before you,
 * optimal human decision across Stand/Hit/Double/Split, NPCs after you, and Dealer).
 */
struct BlackjackOracleResult {
    bool valid = false;
    bool isPreBet = false;
    bool isInsurance = false;
    bool isWaitingOtherTurn = false;
    bool isHumanTurn = false;
    bool isAfterHumanTurn = false;

    bool dealerHasNaturalBlackjack = false;
    bool humanHasNaturalBlackjack = false;

    int previewDealerCount = 0;
    PlayingCard previewDealerCards[10];
    BlackjackHandEval previewDealerEval;

    int previewHumanCount = 0;
    PlayingCard previewHumanCards[10];
    BlackjackHandEval previewHumanEval;

    int yourTurnDeckIdx = 0;
    int yourTurnNextCount = 0;
    PlayingCard yourTurnNextCards[5];

    BlackjackAction bestAction = BlackjackAction::Stand;
    BlackjackOutcome bestOutcome = BlackjackOutcome::None;
    int bestNetHalfUnits = 0;
    int bestDealerFinalTotal = 0;
    bool bestDealerBusts = false;
    int bestHumanNextTotal = 0;
    int bestHumanFinalTotal = 0;
};

/**
 * Pure Blackjack hand evaluation, exact RDR1 blackjack01 deterministic NPC AI,
 * and full-table lookahead oracle (covering pre-bet, insurance, NPC turns, and split/double).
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

/**
 * Exact deterministic NPC strategy lookup extracted from RDR1 blackjack01 (0x13038).
 * dealerUpRank uses PlayingCard::rank encoding (0=2 .. 8=10, 9=J, 10=Q, 11=K, 12=A).
 */
inline BlackjackAction npcStrategyAction(int handTotal, int dealerUpRank, bool canSplit) {
    if (canSplit) {
        switch (handTotal) {
            case 4:  return (dealerUpRank <= 5) ? BlackjackAction::Split : BlackjackAction::Hit;
            case 6:  return BlackjackAction::Hit;
            case 8:  return (dealerUpRank == 3 || dealerUpRank == 4) ? BlackjackAction::Split : BlackjackAction::Hit;
            case 10: return (dealerUpRank <= 7) ? BlackjackAction::Double : BlackjackAction::Hit;
            case 12: return (dealerUpRank <= 4) ? BlackjackAction::Split : BlackjackAction::Hit;
            case 14: return (dealerUpRank <= 5) ? BlackjackAction::Split : BlackjackAction::Hit;
            case 16: return BlackjackAction::Split;
            case 18: return (dealerUpRank <= 7) ? BlackjackAction::Split : BlackjackAction::Stand;
            case 20: return BlackjackAction::Stand;
            default: return BlackjackAction::Stand;
        }
    }

    if (handTotal <= 8) return BlackjackAction::Hit;
    if (handTotal == 9) return (dealerUpRank >= 1 && dealerUpRank <= 4) ? BlackjackAction::Double : BlackjackAction::Hit;
    if (handTotal == 10) return (dealerUpRank <= 7) ? BlackjackAction::Double : BlackjackAction::Hit;
    if (handTotal == 11) return (dealerUpRank <= 11) ? BlackjackAction::Double : BlackjackAction::Hit;
    if (handTotal == 12) return (dealerUpRank >= 2 && dealerUpRank <= 4) ? BlackjackAction::Stand : BlackjackAction::Hit;
    if (handTotal <= 16) return (dealerUpRank <= 4) ? BlackjackAction::Stand : BlackjackAction::Hit;
    return BlackjackAction::Stand;
}

/**
 * Simulates an NPC seat to completion from its current hand index using RDR1's exact
 * blackjack01 AI rules (0x12EBA + 0x13038 + State 15/17 split draw order).
 */
inline void simulateNpcSeat(
    BlackjackSimSeat& seat,
    int dealerUpRank,
    const PlayingCard deck[52],
    int& deckIdx)
{
    if (!seat.participating) return;
    int numHands = std::clamp(seat.numActiveHands, 1, 2);
    int h = std::clamp(seat.curHandIdx, 0, numHands - 1);

    while (h < numHands) {
        if (seat.numCards[h] == 1 && deckIdx < 52 && deck[deckIdx].isValid()) {
            seat.cards[h][seat.numCards[h]++] = deck[deckIdx++];
        }

        while (seat.numCards[h] < 10) {
            BlackjackHandEval ev = evaluate(seat.cards[h], seat.numCards[h]);
            if (ev.total >= 21) {
                break;
            }

            bool canSplit = (seat.numCards[h] == 2 &&
                             cardValue(seat.cards[h][0]) == cardValue(seat.cards[h][1]) &&
                             numHands < 2);

            BlackjackAction act;
            if (canSplit && seat.cards[h][0].rank == 12 && seat.cards[h][1].rank == 12) {
                act = BlackjackAction::Split;
            } else {
                act = npcStrategyAction(ev.total, dealerUpRank, canSplit);
            }

            if (act == BlackjackAction::Double) {
                if (!(seat.numCards[h] <= 2 && seat.chips > 0)) {
                    act = BlackjackAction::Hit;
                }
            }

            if (act == BlackjackAction::Stand) {
                break;
            } else if (act == BlackjackAction::Hit) {
                if (deckIdx >= 52 || !deck[deckIdx].isValid()) break;
                seat.cards[h][seat.numCards[h]++] = deck[deckIdx++];
            } else if (act == BlackjackAction::Double) {
                if (deckIdx >= 52 || !deck[deckIdx].isValid()) break;
                seat.cards[h][seat.numCards[h]++] = deck[deckIdx++];
                break;
            } else if (act == BlackjackAction::Split) {
                PlayingCard secondCard = seat.cards[h][1];
                seat.numCards[h] = 1;
                seat.cards[1][0] = secondCard;
                seat.numCards[1] = 1;
                numHands = 2;
                seat.numActiveHands = 2;
                if (deckIdx < 52 && deck[deckIdx].isValid()) {
                    seat.cards[h][seat.numCards[h]++] = deck[deckIdx++];
                }
            }
        }
        h++;
    }
    seat.curHandIdx = numHands;
}

/**
 * Evaluates a single player hand against the dealer's final hand in half-bet units
 * (+3 = Natural BJ 3:2, +2 = Win 1:1, 0 = Push, -2 = Loss), scaled by stakeMult (1 or 2).
 */
inline int settleSingleHandHalfUnits(
    const BlackjackHandEval& playerEv,
    bool isSplitHand,
    int stakeMult,
    const BlackjackHandEval& dealerFinalEv)
{
    bool playerNatBj = (!isSplitHand && playerEv.isNaturalBlackjack);
    bool dealerNatBj = dealerFinalEv.isNaturalBlackjack;

    if (playerEv.isBust) {
        return -2 * stakeMult;
    }
    if (playerNatBj) {
        if (dealerNatBj) return 0;
        return 3;
    }
    if (dealerNatBj) {
        return -2 * stakeMult;
    }
    if (dealerFinalEv.isBust) {
        return 2 * stakeMult;
    }
    if (playerEv.total > dealerFinalEv.total) {
        return 2 * stakeMult;
    }
    if (playerEv.total < dealerFinalEv.total) {
        return -2 * stakeMult;
    }
    return 0;
}

/**
 * Internal helper structures and recursive search for the exact full-table solver.
 */
namespace Detail {

struct HumanPlayState {
    int numHands = 1;
    int numCards[2] = { 0, 0 };
    int stakeMult[2] = { 1, 1 };
    PlayingCard cards[2][10];
};

struct TerminalEval {
    int netHalfUnits = -1000;
    int dealerFinalTotal = 0;
    bool dealerBusts = false;
    int humanFinalTotal = 0;
    int actionPriority = 0;
};

/**
 * Returns true if candidate a is strictly better than b (higher net payout,
 * then higher tie-break priority favoring simpler actions).
 */
inline bool isBetterTerminal(const TerminalEval& a, const TerminalEval& b) {
    if (a.netHalfUnits != b.netHalfUnits) return a.netHalfUnits > b.netHalfUnits;
    return a.actionPriority > b.actionPriority;
}

/**
 * Simulates all seats after humanSeat and then the Dealer (hits <= 16, stands >= 17),
 * returning the exact net payout across all human hands.
 */
inline TerminalEval finishTableAndSettle(
    const HumanPlayState& hp,
    int focusHandIdx,
    const BlackjackSimSeat seats[3],
    int humanSeat,
    const PlayingCard dealerCardsIn[10],
    int dealerNumIn,
    const PlayingCard deck[52],
    int deckIdx,
    int firstActionPriority)
{
    int dealerUpRank = (dealerNumIn >= 2) ? dealerCardsIn[1].rank : 0;
    bool anyNonBustPlayer = false;

    for (int s = 0; s < 3; ++s) {
        if (!seats[s].participating) continue;
        if (s < humanSeat) {
            int nh = std::clamp(seats[s].numActiveHands, 1, 2);
            for (int h = 0; h < nh; ++h) {
                if (seats[s].numCards[h] > 0 && !evaluate(seats[s].cards[h], seats[s].numCards[h]).isBust) {
                    anyNonBustPlayer = true;
                }
            }
        } else if (s == humanSeat) {
            for (int h = 0; h < hp.numHands; ++h) {
                if (hp.numCards[h] > 0 && !evaluate(hp.cards[h], hp.numCards[h]).isBust) {
                    anyNonBustPlayer = true;
                }
            }
        } else {
            BlackjackSimSeat npc = seats[s];
            npc.curHandIdx = 0;
            simulateNpcSeat(npc, dealerUpRank, deck, deckIdx);
            int nh = std::clamp(npc.numActiveHands, 1, 2);
            for (int h = 0; h < nh; ++h) {
                if (npc.numCards[h] > 0 && !evaluate(npc.cards[h], npc.numCards[h]).isBust) {
                    anyNonBustPlayer = true;
                }
            }
        }
    }

    PlayingCard dCards[10];
    int dCount = std::clamp(dealerNumIn, 0, 10);
    for (int i = 0; i < dCount; ++i) dCards[i] = dealerCardsIn[i];

    BlackjackHandEval dEv = evaluate(dCards, dCount);
    while (anyNonBustPlayer && dEv.total <= 16 && dCount < 10 && deckIdx < 52 && deck[deckIdx].isValid()) {
        dCards[dCount++] = deck[deckIdx++];
        dEv = evaluate(dCards, dCount);
    }

    bool isSplit = (hp.numHands >= 2);
    int totalNet = 0;
    for (int h = 0; h < hp.numHands; ++h) {
        BlackjackHandEval hEv = evaluate(hp.cards[h], hp.numCards[h]);
        totalNet += settleSingleHandHalfUnits(hEv, isSplit, hp.stakeMult[h], dEv);
    }

    int focusIdx = std::clamp(focusHandIdx, 0, hp.numHands - 1);
    TerminalEval out;
    out.netHalfUnits = totalNet;
    out.dealerFinalTotal = dEv.total;
    out.dealerBusts = dEv.isBust;
    out.humanFinalTotal = evaluate(hp.cards[focusIdx], hp.numCards[focusIdx]).total;
    out.actionPriority = firstActionPriority;
    return out;
}

/**
 * Recursively solves optimal human play starting from hand hIdx (supporting Stand,
 * multi-Hit, Double Down, and Split with exact RDR1 split card draw ordering).
 */
inline TerminalEval solveHumanHand(
    HumanPlayState hp,
    int hIdx,
    int focusHandIdx,
    bool canDouble,
    bool canSplit,
    const BlackjackSimSeat seats[3],
    int humanSeat,
    const PlayingCard dealerCards[10],
    int dealerNum,
    const PlayingCard deck[52],
    int deckIdx,
    int depth,
    int inheritedPriority)
{
    if (hp.numCards[hIdx] == 1 && deckIdx < 52 && deck[deckIdx].isValid()) {
        hp.cards[hIdx][hp.numCards[hIdx]++] = deck[deckIdx++];
    }

    BlackjackHandEval ev = evaluate(hp.cards[hIdx], hp.numCards[hIdx]);
    auto finishThisHand = [&](const HumanPlayState& nextHp, int nextIdx, int prio) -> TerminalEval {
        if (hIdx == 0 && nextHp.numHands == 2) {
            return solveHumanHand(
                nextHp, 1, focusHandIdx, canDouble, false,
                seats, humanSeat, dealerCards, dealerNum, deck, nextIdx, depth + 1, prio);
        }
        return finishTableAndSettle(
            nextHp, focusHandIdx, seats, humanSeat, dealerCards, dealerNum, deck, nextIdx, prio);
    };

    if (ev.total >= 21 || hp.numCards[hIdx] >= 10 || depth >= 14) {
        return finishThisHand(hp, deckIdx, inheritedPriority);
    }

    TerminalEval best = finishThisHand(hp, deckIdx, inheritedPriority);

    if (deckIdx < 52 && deck[deckIdx].isValid()) {
        HumanPlayState hitHp = hp;
        hitHp.cards[hIdx][hitHp.numCards[hIdx]++] = deck[deckIdx];
        TerminalEval hitRes = solveHumanHand(
            hitHp, hIdx, focusHandIdx, false, false,
            seats, humanSeat, dealerCards, dealerNum, deck, deckIdx + 1, depth + 1, inheritedPriority);
        if (isBetterTerminal(hitRes, best)) {
            best = hitRes;
        }
    }

    if (canDouble && hp.numCards[hIdx] == 2 && deckIdx < 52 && deck[deckIdx].isValid()) {
        HumanPlayState dblHp = hp;
        dblHp.cards[hIdx][dblHp.numCards[hIdx]++] = deck[deckIdx];
        dblHp.stakeMult[hIdx] = 2;
        TerminalEval dblRes = finishThisHand(dblHp, deckIdx + 1, inheritedPriority);
        if (isBetterTerminal(dblRes, best)) {
            best = dblRes;
        }
    }

    if (canSplit && hp.numHands == 1 && hIdx == 0 && hp.numCards[0] == 2 &&
        cardValue(hp.cards[0][0]) == cardValue(hp.cards[0][1]) &&
        deckIdx + 1 < 52 && deck[deckIdx].isValid()) {
        HumanPlayState spHp = hp;
        spHp.numHands = 2;
        spHp.cards[1][0] = spHp.cards[0][1];
        spHp.numCards[1] = 1;
        spHp.stakeMult[1] = 1;
        spHp.numCards[0] = 1;
        spHp.cards[0][spHp.numCards[0]++] = deck[deckIdx];
        TerminalEval spRes = solveHumanHand(
            spHp, 0, focusHandIdx, canDouble, false,
            seats, humanSeat, dealerCards, dealerNum, deck, deckIdx + 1, depth + 1, inheritedPriority);
        if (isBetterTerminal(spRes, best)) {
            best = spRes;
        }
    }

    return best;
}

}

/**
 * Runs the complete exact RDR1 blackjack01 table oracle for any phase (Betting, Dealing,
 * Insurance, NPC turns, Human turn, or Dealer resolution).
 */
inline BlackjackOracleResult solveTable(const BlackjackSimInput& in) {
    BlackjackOracleResult out;
    if (in.humanSeat < 0 || in.humanSeat >= 3) return out;
    if (in.deckNextIdx < 0 || in.deckNextIdx > 52) return out;

    int deckIdx = in.deckNextIdx;
    PlayingCard dCards[10];
    int dCount = std::clamp(in.dealerNumCards, 0, 10);
    for (int i = 0; i < dCount; ++i) dCards[i] = in.dealerCards[i];

    BlackjackSimSeat seats[3] = { in.seats[0], in.seats[1], in.seats[2] };
    if (!seats[in.humanSeat].occupied) return out;

    bool isPreBet = (in.gamePhase == 0 && dCount == 0 && seats[in.humanSeat].numCards[0] == 0);
    out.isPreBet = isPreBet;
    out.isInsurance = (in.gamePhase == 1);

    if (isPreBet) {
        for (int s = 0; s < 3; ++s) {
            seats[s].participating = seats[s].occupied && (seats[s].chips > 0 || seats[s].bet[0] > 0);
            seats[s].numActiveHands = seats[s].participating ? 1 : 0;
            seats[s].curHandIdx = 0;
            seats[s].numCards[0] = 0;
            seats[s].numCards[1] = 0;
        }
    }

    if (dCount < 2) {
        for (int round = 0; round < 2; ++round) {
            for (int s = 0; s < 3; ++s) {
                if (seats[s].participating && seats[s].numCards[0] <= round) {
                    if (deckIdx >= 52 || !in.deck[deckIdx].isValid()) return out;
                    seats[s].cards[0][seats[s].numCards[0]++] = in.deck[deckIdx++];
                    if (seats[s].numActiveHands < 1) seats[s].numActiveHands = 1;
                }
            }
            if (dCount <= round) {
                if (deckIdx >= 52 || !in.deck[deckIdx].isValid()) return out;
                dCards[dCount++] = in.deck[deckIdx++];
            }
        }
    }

    if (dCount < 2 || seats[in.humanSeat].numCards[0] < 1) return out;

    out.previewDealerCount = dCount;
    for (int i = 0; i < dCount; ++i) out.previewDealerCards[i] = dCards[i];
    out.previewDealerEval = evaluate(dCards, dCount);

    int humanCurHand = std::clamp(seats[in.humanSeat].curHandIdx, 0, std::max(0, seats[in.humanSeat].numActiveHands - 1));
    out.previewHumanCount = seats[in.humanSeat].numCards[humanCurHand];
    for (int i = 0; i < out.previewHumanCount; ++i) {
        out.previewHumanCards[i] = seats[in.humanSeat].cards[humanCurHand][i];
    }
    out.previewHumanEval = evaluate(out.previewHumanCards, out.previewHumanCount);

    out.dealerHasNaturalBlackjack = (dCount == 2 && out.previewDealerEval.isNaturalBlackjack);
    out.humanHasNaturalBlackjack = (seats[in.humanSeat].numActiveHands <= 1 &&
                                    seats[in.humanSeat].numCards[0] == 2 &&
                                    evaluate(seats[in.humanSeat].cards[0], 2).isNaturalBlackjack);

    int dealerUpRank = dCards[1].rank;

    bool dealerAceImmediateBj = (dealerUpRank == 12 && out.dealerHasNaturalBlackjack);
    if (dealerAceImmediateBj && in.gamePhase <= 1) {
        out.valid = true;
        out.yourTurnDeckIdx = deckIdx;
        out.yourTurnNextCount = 0;
        for (int i = 0; i < 5 && (deckIdx + i) < 52; ++i) {
            if (in.deck[deckIdx + i].isValid()) {
                out.yourTurnNextCards[out.yourTurnNextCount++] = in.deck[deckIdx + i];
            }
        }
        out.bestAction = BlackjackAction::Stand;
        out.bestDealerFinalTotal = 21;
        out.bestDealerBusts = false;
        out.bestHumanFinalTotal = out.previewHumanEval.total;
        out.bestHumanNextTotal = out.previewHumanEval.total;
        if (out.humanHasNaturalBlackjack) {
            out.bestNetHalfUnits = 0;
            out.bestOutcome = BlackjackOutcome::Push;
        } else {
            out.bestNetHalfUnits = -2;
            out.bestOutcome = BlackjackOutcome::Lose;
        }
        return out;
    }

    if (in.gamePhase >= 3 || (in.gamePhase == 2 && in.curSeat > in.humanSeat)) {
        out.isAfterHumanTurn = true;
        out.yourTurnDeckIdx = deckIdx;
        out.yourTurnNextCount = 0;
        for (int i = 0; i < 5 && (deckIdx + i) < 52; ++i) {
            if (in.deck[deckIdx + i].isValid()) {
                out.yourTurnNextCards[out.yourTurnNextCount++] = in.deck[deckIdx + i];
            }
        }

        if (in.gamePhase == 2) {
            for (int s = in.curSeat; s < 3; ++s) {
                if (!seats[s].participating) continue;
                if (s > in.curSeat) seats[s].curHandIdx = 0;
                simulateNpcSeat(seats[s], dealerUpRank, in.deck, deckIdx);
            }
        }

        bool anyAlive = false;
        for (int s = 0; s < 3; ++s) {
            if (!seats[s].participating) continue;
            int nh = std::clamp(seats[s].numActiveHands, 1, 2);
            for (int h = 0; h < nh; ++h) {
                if (seats[s].numCards[h] > 0 && !evaluate(seats[s].cards[h], seats[s].numCards[h]).isBust) {
                    anyAlive = true;
                }
            }
        }

        BlackjackHandEval dEv = evaluate(dCards, dCount);
        while (anyAlive && dEv.total <= 16 && dCount < 10 && deckIdx < 52 && in.deck[deckIdx].isValid()) {
            dCards[dCount++] = in.deck[deckIdx++];
            dEv = evaluate(dCards, dCount);
        }

        int nh = std::clamp(seats[in.humanSeat].numActiveHands, 1, 2);
        bool isSplit = (nh >= 2);
        int baseBet = std::max(1, seats[in.humanSeat].bet[0]);
        if (isSplit && seats[in.humanSeat].bet[1] > 0) {
            baseBet = std::min(baseBet, seats[in.humanSeat].bet[1]);
        }
        int totalNet = 0;
        for (int h = 0; h < nh; ++h) {
            int mult = (seats[in.humanSeat].bet[h] >= baseBet * 2) ? 2 : 1;
            BlackjackHandEval hEv = evaluate(seats[in.humanSeat].cards[h], seats[in.humanSeat].numCards[h]);
            totalNet += settleSingleHandHalfUnits(hEv, isSplit, mult, dEv);
        }

        out.valid = true;
        out.bestAction = BlackjackAction::Stand;
        out.bestNetHalfUnits = totalNet;
        out.bestOutcome = (totalNet > 0) ? BlackjackOutcome::Win
                        : (totalNet == 0 ? BlackjackOutcome::Push : BlackjackOutcome::Lose);
        out.bestDealerFinalTotal = dEv.total;
        out.bestDealerBusts = dEv.isBust;
        out.bestHumanFinalTotal = out.previewHumanEval.total;
        out.bestHumanNextTotal = out.previewHumanEval.total;
        return out;
    }

    if (in.gamePhase < 2) {
        for (int s = 0; s < in.humanSeat; ++s) {
            if (!seats[s].participating) continue;
            seats[s].curHandIdx = 0;
            simulateNpcSeat(seats[s], dealerUpRank, in.deck, deckIdx);
        }
    } else if (in.curSeat < in.humanSeat) {
        out.isWaitingOtherTurn = true;
        for (int s = in.curSeat; s < in.humanSeat; ++s) {
            if (!seats[s].participating) continue;
            if (s > in.curSeat) seats[s].curHandIdx = 0;
            simulateNpcSeat(seats[s], dealerUpRank, in.deck, deckIdx);
        }
    } else {
        out.isHumanTurn = true;
    }

    out.yourTurnDeckIdx = deckIdx;
    out.yourTurnNextCount = 0;
    for (int i = 0; i < 5 && (deckIdx + i) < 52; ++i) {
        if (in.deck[deckIdx + i].isValid()) {
            out.yourTurnNextCards[out.yourTurnNextCount++] = in.deck[deckIdx + i];
        }
    }

    Detail::HumanPlayState hp;
    hp.numHands = std::clamp(seats[in.humanSeat].numActiveHands, 1, 2);
    int splitBaseBet = std::max(1, seats[in.humanSeat].bet[0]);
    if (hp.numHands >= 2 && seats[in.humanSeat].bet[1] > 0) {
        splitBaseBet = std::min(splitBaseBet, seats[in.humanSeat].bet[1]);
    }
    for (int h = 0; h < hp.numHands; ++h) {
        hp.numCards[h] = seats[in.humanSeat].numCards[h];
        hp.stakeMult[h] = (hp.numHands >= 2 && seats[in.humanSeat].bet[h] >= splitBaseBet * 2) ? 2 : 1;
        for (int c = 0; c < hp.numCards[h]; ++c) {
            hp.cards[h][c] = seats[in.humanSeat].cards[h][c];
        }
    }

    int actHand = (in.gamePhase == 2 && in.curSeat == in.humanSeat)
        ? std::clamp(seats[in.humanSeat].curHandIdx, 0, hp.numHands - 1)
        : 0;

    if (hp.numCards[actHand] == 1 && deckIdx < 52 && in.deck[deckIdx].isValid()) {
        hp.cards[actHand][hp.numCards[actHand]++] = in.deck[deckIdx++];
        out.previewHumanCount = hp.numCards[actHand];
        for (int i = 0; i < hp.numCards[actHand]; ++i) out.previewHumanCards[i] = hp.cards[actHand][i];
        out.previewHumanEval = evaluate(out.previewHumanCards, out.previewHumanCount);
    }

    int currentBet = seats[in.humanSeat].bet[actHand];
    bool canAffordExtra = isPreBet
        ? (seats[in.humanSeat].chips >= std::max(2, in.minBet * 2))
        : (currentBet > 0 && seats[in.humanSeat].chips >= currentBet);

    BlackjackHandEval curEv = evaluate(hp.cards[actHand], hp.numCards[actHand]);

    Detail::TerminalEval bestTerm;
    BlackjackAction bestAct = BlackjackAction::Stand;
    int bestNextTot = curEv.total;

    auto evalStand = [&]() -> Detail::TerminalEval {
        if (actHand == 0 && hp.numHands == 2) {
            return Detail::solveHumanHand(
                hp, 1, actHand, canAffordExtra, false,
                seats, in.humanSeat, dCards, dCount, in.deck, deckIdx, 1, 4);
        }
        return Detail::finishTableAndSettle(
            hp, actHand, seats, in.humanSeat, dCards, dCount, in.deck, deckIdx, 4);
    };

    bestTerm = evalStand();
    bestAct = BlackjackAction::Stand;
    bestNextTot = curEv.total;

    if (curEv.total < 21 && hp.numCards[actHand] < 10 && deckIdx < 52 && in.deck[deckIdx].isValid()) {
        Detail::HumanPlayState hitHp = hp;
        hitHp.cards[actHand][hitHp.numCards[actHand]++] = in.deck[deckIdx];
        int nextHitTot = evaluate(hitHp.cards[actHand], hitHp.numCards[actHand]).total;
        Detail::TerminalEval hitTerm = Detail::solveHumanHand(
            hitHp, actHand, actHand, false, false,
            seats, in.humanSeat, dCards, dCount, in.deck, deckIdx + 1, 1, 3);
        if (Detail::isBetterTerminal(hitTerm, bestTerm)) {
            bestTerm = hitTerm;
            bestAct = BlackjackAction::Hit;
            bestNextTot = nextHitTot;
        }

        if (canAffordExtra && hp.numCards[actHand] == 2) {
            Detail::HumanPlayState dblHp = hp;
            dblHp.cards[actHand][dblHp.numCards[actHand]++] = in.deck[deckIdx];
            dblHp.stakeMult[actHand] = 2;
            Detail::TerminalEval dblTerm = (actHand == 0 && dblHp.numHands == 2)
                ? Detail::solveHumanHand(
                      dblHp, 1, actHand, canAffordExtra, false,
                      seats, in.humanSeat, dCards, dCount, in.deck, deckIdx + 1, 1, 2)
                : Detail::finishTableAndSettle(
                      dblHp, actHand, seats, in.humanSeat, dCards, dCount, in.deck, deckIdx + 1, 2);
            if (Detail::isBetterTerminal(dblTerm, bestTerm)) {
                bestTerm = dblTerm;
                bestAct = BlackjackAction::Double;
                bestNextTot = nextHitTot;
            }
        }

        if (canAffordExtra && hp.numHands == 1 && actHand == 0 && hp.numCards[0] == 2 &&
            cardValue(hp.cards[0][0]) == cardValue(hp.cards[0][1]) && deckIdx + 1 < 52) {
            Detail::HumanPlayState spHp = hp;
            spHp.numHands = 2;
            spHp.cards[1][0] = spHp.cards[0][1];
            spHp.numCards[1] = 1;
            spHp.stakeMult[1] = 1;
            spHp.numCards[0] = 1;
            spHp.cards[0][spHp.numCards[0]++] = in.deck[deckIdx];
            int splitNextTot = evaluate(spHp.cards[0], spHp.numCards[0]).total;
            Detail::TerminalEval spTerm = Detail::solveHumanHand(
                spHp, 0, 0, canAffordExtra, false,
                seats, in.humanSeat, dCards, dCount, in.deck, deckIdx + 1, 1, 1);
            if (Detail::isBetterTerminal(spTerm, bestTerm)) {
                bestTerm = spTerm;
                bestAct = BlackjackAction::Split;
                bestNextTot = splitNextTot;
            }
        }
    }

    out.valid = true;
    out.bestAction = bestAct;
    out.bestNetHalfUnits = bestTerm.netHalfUnits;
    out.bestOutcome = (bestTerm.netHalfUnits > 0) ? BlackjackOutcome::Win
                    : (bestTerm.netHalfUnits == 0 ? BlackjackOutcome::Push : BlackjackOutcome::Lose);
    out.bestDealerFinalTotal = bestTerm.dealerFinalTotal;
    out.bestDealerBusts = bestTerm.dealerBusts;
    out.bestHumanNextTotal = bestNextTot;
    out.bestHumanFinalTotal = bestTerm.humanFinalTotal;
    return out;
}

}
