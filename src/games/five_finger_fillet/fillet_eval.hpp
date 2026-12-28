#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

/**
 * Logical key in RDR1 PC Five Finger Fillet sequences (keys 1..4 on keyboard,
 * corresponding to internal script codes 0 -> 1, 3 -> 2, 2 -> 3, 1 -> 4).
 */
enum class FilletButton : int {
    None = -1,
    Key1 = 0,
    Key2 = 1,
    Key3 = 2,
    Key4 = 3
};

/**
 * Snapshot of an active Five Finger Fillet round read from RDR1's script stack.
 */
struct FilletState {
    bool active = false;
    bool playerTurn = false;
    bool roundActive = false;
    int roundNumber = 0;
    int totalRounds = 3;
    int currentLap = 0;
    int totalLaps = 2;
    int currentStep = 0;
    float timeRemainingSec = 0.0f;
    float timeLimitSec = 0.0f;
    std::vector<FilletButton> sequence;
};

/**
 * Pure evaluation helpers for Five Finger Fillet sequence preview and assisted cadence.
 */
namespace FilletEval {

/**
 * Maps an RDR1 Five Finger Fillet internal button code from the script table
 * (0, 3, 2, 1) to the corresponding PC keyboard key (Key1..Key4).
 */
inline FilletButton mapScriptCode(int code) {
    switch (code) {
        case 0: return FilletButton::Key1;
        case 3: return FilletButton::Key2;
        case 2: return FilletButton::Key3;
        case 1: return FilletButton::Key4;
        default: return FilletButton::None;
    }
}

/**
 * Builds the ordered queue of upcoming keys starting at state.currentStep,
 * wrapping cleanly across remaining laps up to maxPreview entries.
 */
inline std::vector<FilletButton> buildUpcomingQueue(const FilletState& state, size_t maxPreview = 6) {
    std::vector<FilletButton> out;
    if (state.sequence.empty() || maxPreview == 0) return out;

    int seqLen = static_cast<int>(state.sequence.size());
    int totalLaps = std::max(1, state.totalLaps);
    int curLap = std::clamp(state.currentLap, 0, totalLaps - 1);
    int curStep = std::max(0, state.currentStep);

    int totalSteps = totalLaps * seqLen + 1;
    int absoluteStep = curLap * seqLen + curStep;
    int remaining = std::max(0, totalSteps - absoluteStep);
    size_t count = std::min(maxPreview, static_cast<size_t>(remaining));

    out.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        size_t idx = static_cast<size_t>(absoluteStep + static_cast<int>(i)) % static_cast<size_t>(seqLen);
        out.push_back(state.sequence[idx]);
    }
    return out;
}

/**
 * Returns the normalized time remaining fraction in [0.0, 1.0].
 */
inline float normalizedTimeRemaining(const FilletState& state) {
    if (state.timeLimitSec <= 0.001f) return 0.0f;
    return std::clamp(state.timeRemainingSec / state.timeLimitSec, 0.0f, 1.0f);
}

/**
 * Returns a safe auto-press interval in milliseconds tailored to the current round speed
 * while staying comfortably ahead of the round timer.
 */
inline uint64_t recommendedAutoPressDelayMs(const FilletState& state) {
    if (state.sequence.empty()) return 210;
    int totalLaps = std::max(1, state.totalLaps);
    int seqLen = static_cast<int>(state.sequence.size());
    int stepsPerLap = seqLen + 1;
    int totalSteps = totalLaps * stepsPerLap;
    int curLap = std::clamp(state.currentLap, 0, totalLaps - 1);
    int curStep = std::clamp(state.currentStep, 0, seqLen);
    int curAbs = curLap * stepsPerLap + curStep;
    int remainingSteps = std::max(1, totalSteps - curAbs);
    if (state.timeRemainingSec > 0.5f) {
        float budgetPerStepMs = (state.timeRemainingSec * 1000.0f * 0.72f) / static_cast<float>(remainingSteps);
        float minFloor = (curStep >= seqLen) ? 215.0f : 195.0f;
        return static_cast<uint64_t>(std::clamp(budgetPerStepMs, minFloor, 235.0f));
    }
    return 205;
}

}
