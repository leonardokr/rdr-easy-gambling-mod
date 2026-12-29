#pragma once

#include <algorithm>
#include <cmath>

/**
 * Horizontal alignment classification relative to the target horseshoe stake.
 */
enum class HorseshoeAimStatus {
    AimRight,
    Aligned,
    AimLeft
};

/**
 * Release meter classification relative to the Ringer sweet spot and swing momentum.
 */
enum class HorseshoePowerStatus {
    Idle,
    BuildSwing,
    Short,
    Ringer,
    Long
};

/**
 * Snapshot of an active RDR1 Horseshoes match read from the horseshoes script thread.
 */
struct HorseshoesState {
    bool active = false;
    bool playerTurn = false;
    bool isAiming = false;
    bool isSwinging = false;
    int playerScore = 0;
    int opponentScore = 0;
    int throwNumber = 1;
    int totalThrowsPerTurn = 2;
    float aimErrorDeg = 0.0f;
    float aimToleranceDeg = 1.50f;
    float swingPowerNorm = 0.5f;
    float swingVelocity = 0.0f;
    float stakeDistanceMeters = 11.60f;
    float ringerMinNorm = 0.63f;
    float ringerMaxNorm = 0.70f;
    float ringerCenterNorm = 0.665f;
    float playerClosestMeters = -1.0f;
    float opponentClosestMeters = -1.0f;
};

/**
 * Pure math and timing helpers for Horseshoes stake alignment and Ringer auto-release.
 */
namespace HorseshoesEval {

/**
 * Classifies horizontal aim offset (negative = aiming left of stake, positive = aiming right).
 */
inline HorseshoeAimStatus classifyAim(float aimErrorDeg, float toleranceDeg) {
    if (std::fabs(aimErrorDeg) <= toleranceDeg) return HorseshoeAimStatus::Aligned;
    return (aimErrorDeg < 0.0f) ? HorseshoeAimStatus::AimRight : HorseshoeAimStatus::AimLeft;
}

/**
 * Maps a signed aim error in degrees into [0.0, 1.0] for rendering on a bubble level meter,
 * where 0.5 is dead-center on the stake and +/-maxRangeDeg maps to the meter edges.
 */
inline float aimErrorToMeterNorm(float aimErrorDeg, float maxRangeDeg = 15.0f) {
    if (maxRangeDeg <= 0.001f) return 0.5f;
    return std::clamp(0.5f + (aimErrorDeg / (2.0f * maxRangeDeg)), 0.0f, 1.0f);
}

/**
 * Minimum forward arm angular velocity (rad/s) required for a full-distance Ringer throw.
 * Weak initial swings (~0.5..1.5) drop short at the player's feet; full W/S swings reach ~2.8..3.1.
 */
inline constexpr float kMinRingerSwingVelocity = 2.60f;

/**
 * Classifies the current swing power meter value against the Ringer sweet-spot interval
 * and required forward throw momentum.
 */
inline HorseshoePowerStatus classifyPower(
    bool isSwinging,
    float powerNorm,
    float swingVelocity,
    float minNorm,
    float maxNorm)
{
    if (!isSwinging) return HorseshoePowerStatus::Idle;
    if (swingVelocity < kMinRingerSwingVelocity) return HorseshoePowerStatus::BuildSwing;
    if (powerNorm < minNorm) return HorseshoePowerStatus::Short;
    if (powerNorm > maxNorm) return HorseshoePowerStatus::Long;
    return HorseshoePowerStatus::Ringer;
}

/**
 * Solves the exact RDR1 Horseshoes ballistic release power norm [0.52..0.78] required
 * for a horseshoe launched at |v| = 3.5 * swingVelocity and theta = (pwr - 0.5) * 160 deg
 * to land directly on the iron stake at stakeDistMeters (accounting for ~0.35m slide).
 */
inline float solveIdealRingerPower(float stakeDistMeters, float swingVelocity) {
    constexpr float kGravity = 9.81f;
    constexpr float kLaunchHeight = 1.00f;
    constexpr float kSlideMargin = 0.34f;
    constexpr float kSpeedPerVel = 3.50f;
    constexpr float kDegPerNorm = 160.0f;
    constexpr float kDegToRad = 0.0174532925f;

    float targetFlight = std::clamp(stakeDistMeters - kSlideMargin, 4.0f, 25.0f);
    float effVel = std::clamp(swingVelocity, 2.95f, 3.06f);
    float speed = effVel * kSpeedPerVel;

    float lo = 0.52f;
    float hi = 0.78f;
    for (int iter = 0; iter < 16; ++iter) {
        float mid = (lo + hi) * 0.5f;
        float theta = (mid - 0.50f) * kDegPerNorm * kDegToRad;
        float vh = speed * std::cos(theta);
        float vy = speed * std::sin(theta);
        float flightTime = (vy + std::sqrt(vy * vy + 2.0f * kGravity * kLaunchHeight)) / kGravity;
        float range = vh * flightTime;
        if (range < targetFlight) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return (lo + hi) * 0.5f;
}

/**
 * Detects the exact forward-swing crossing of the ballistic Ringer release point at full throw
 * momentum (after a full backswing), compensating for measured ~35.5ms native release latency.
 */
inline bool shouldTriggerAutoRelease(
    bool wasSwinging,
    bool isSwinging,
    bool armedByBackswing,
    float prevPowerNorm,
    float curPowerNorm,
    float swingVelocity,
    float stakeDistMeters,
    float ringerMaxNorm)
{
    if (!wasSwinging || !isSwinging || !armedByBackswing) return false;
    if (swingVelocity < kMinRingerSwingVelocity) return false;
    if (curPowerNorm <= prevPowerNorm + 0.001f) return false;
    float idealCenter = solveIdealRingerPower(stakeDistMeters, swingVelocity);
    float leadNorm = std::clamp(swingVelocity * 0.5f * 0.025f, 0.025f, 0.055f);
    float target = idealCenter - leadNorm;
    if (prevPowerNorm <= target && curPowerNorm >= target) return true;
    return (curPowerNorm >= target && curPowerNorm <= std::max(ringerMaxNorm, idealCenter));
}

}
