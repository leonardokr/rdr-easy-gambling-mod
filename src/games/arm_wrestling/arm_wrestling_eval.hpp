#pragma once

#include <algorithm>
#include <cstdint>
#include <string>

/**
 * Tactical recommendation for the current Arm Wrestling moment.
 */
enum class ArmWrestlingTactic {
    Waiting,
    HoldDefend,
    PushNow,
    SlamFinish
};

/**
 * Snapshot of an active RDR1 Arm Wrestling match read from the arm wrestling script thread.
 */
struct ArmWrestlingState {
    bool active = false;
    bool matchLive = false;
    bool opponentPushing = false;
    bool slamWindowOpen = false;
    bool rechargingStamina = false;
    float armProgress = 0.0f;
    float playerStamina = 1.0f;
    float opponentStamina = 1.0f;
    std::wstring opponentName;
};

/**
 * Pure tactical evaluation and assist cadence helpers for Arm Wrestling.
 */
namespace ArmWrestlingEval {

inline constexpr float kLowStaminaGuard = 0.25f;
inline constexpr float kRechargeResumeStamina = 0.80f;
inline constexpr float kSlamProgressThreshold = 0.75f;

/**
 * Updates the stamina recharge hysteresis latch so Auto-Wrestle holds cleanly until
 * stamina recovers to kRechargeResumeStamina instead of oscillating at the low threshold.
 */
inline bool updateRechargeLatch(bool wasRecharging, float playerStamina) {
    if (playerStamina < kLowStaminaGuard) return true;
    if (wasRecharging && playerStamina < kRechargeResumeStamina) return true;
    return false;
}

/**
 * Maps signed arm progress in [-1.0 (losing), +1.0 (pin)] to [0.0, 1.0] for rendering.
 */
inline float armProgressToMeterNorm(float armProgress) {
    return std::clamp((armProgress + 1.0f) * 0.5f, 0.0f, 1.0f);
}

/**
 * Classifies the optimal tactic based on live stamina, recharge hysteresis,
 * opponent strain state, and pin proximity.
 */
inline ArmWrestlingTactic classifyTactic(const ArmWrestlingState& state) {
    if (!state.active || !state.matchLive) return ArmWrestlingTactic::Waiting;
    if (state.slamWindowOpen || state.armProgress >= kSlamProgressThreshold) {
        return ArmWrestlingTactic::SlamFinish;
    }
    if (state.opponentPushing) {
        return ArmWrestlingTactic::HoldDefend;
    }
    if (state.playerStamina < kLowStaminaGuard || state.rechargingStamina) {
        return ArmWrestlingTactic::HoldDefend;
    }
    return ArmWrestlingTactic::PushNow;
}

/**
 * Computes the optimal Auto-Wrestle pulse interval in milliseconds while pushing or slamming,
 * staying fast when stamina is healthy and moderating pace as stamina drops.
 */
inline uint64_t recommendedMashIntervalMs(const ArmWrestlingState& state) {
    ArmWrestlingTactic tactic = classifyTactic(state);
    if (tactic == ArmWrestlingTactic::SlamFinish) return 55;
    if (state.playerStamina >= 0.55f) return 65;
    if (state.playerStamina >= 0.35f) return 85;
    return 105;
}

}
