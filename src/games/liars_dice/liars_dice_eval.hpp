#pragma once

#include <array>

/**
 * Classification of the active table bid against the exact dice on the table.
 */
enum class BidVerdict : int {
    None = 0,
    Bluff = 1,
    Exact = 2,
    True = 3
};

/**
 * Aggregated dice counts and active-bid evaluation for Red Dead Redemption 1 Liar's Dice.
 *
 * In RDR1 Liar's Dice, face 1 is not wild; every face 1..6 counts strictly for itself.
 */
struct LiarsDiceSummary {
    int totalDice = 0;
    std::array<int, 7> faceCounts = {};
    int bestFace = 0;
    int bestFaceCount = 0;
    int bidActualCount = 0;
    BidVerdict verdict = BidVerdict::None;
};

/**
 * Pure Liar's Dice counting and bid evaluation helpers.
 */
namespace LiarsDiceEval {

/**
 * Computes total dice, per-face counts (indices 1..6), most frequent face, and
 * exact verdict for an optional active bid (bidQty > 0 and bidFace in 1..6).
 */
inline LiarsDiceSummary evaluate(const int* allDice, int count, int bidQty, int bidFace) {
    LiarsDiceSummary out;
    if (allDice && count > 0) {
        for (int i = 0; i < count; ++i) {
            int f = allDice[i];
            if (f >= 1 && f <= 6) {
                out.faceCounts[static_cast<size_t>(f)]++;
                out.totalDice++;
            }
        }
    }

    for (int f = 6; f >= 1; --f) {
        int c = out.faceCounts[static_cast<size_t>(f)];
        if (c > out.bestFaceCount) {
            out.bestFaceCount = c;
            out.bestFace = f;
        }
    }

    if (bidQty > 0 && bidFace >= 1 && bidFace <= 6) {
        out.bidActualCount = out.faceCounts[static_cast<size_t>(bidFace)];
        if (out.bidActualCount < bidQty) {
            out.verdict = BidVerdict::Bluff;
        } else if (out.bidActualCount == bidQty) {
            out.verdict = BidVerdict::Exact;
        } else {
            out.verdict = BidVerdict::True;
        }
    }

    return out;
}

}
