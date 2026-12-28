#include "games/horseshoes/horseshoes_game.hpp"
#include "core/draw_primitives.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <string>

namespace {

using namespace Gdiplus;
using DrawPrimitives::drawCheckboxRow;
using DrawPrimitives::drawPanelFrame;
using DrawPrimitives::drawTargetMeter;
using DrawPrimitives::hashMix;
using DrawPrimitives::toGdiColor;

/**
 * Verified RDR1 (PC x64) Horseshoes script hash and stack offsets.
 */
constexpr uint32_t kHorseshoesProgHash      = 0xE6BD4247u;
constexpr size_t   kHorseshoesMinStackSlots = 520;
constexpr int      kOffSwingVelocity        = 62;
constexpr int      kOffSwingRaw             = 64;
constexpr int      kOffSwingState           = 68;
constexpr int      kOffOppScore             = 135;
constexpr int      kOffOppShoeHeader        = 154;
constexpr int      kOffOppShoe0Dist         = 156;
constexpr int      kOffOppShoe1Dist         = 192;
constexpr int      kOffPlayerScore          = 267;
constexpr int      kOffPlayerPowerNorm      = 269;
constexpr int      kOffPlayerAimRad         = 270;
constexpr int      kOffPlayerThrowsTaken    = 273;
constexpr int      kOffPlayerThrowsPerTurn  = 274;
constexpr int      kOffPlayerShoeHeader     = 286;
constexpr int      kOffPlayerShoe0Dist      = 288;
constexpr int      kOffPlayerShoe1Dist      = 324;
constexpr int      kOffStakeCount           = 416;
constexpr int      kOffStakeDistance        = 429;
constexpr int      kOffMatchState           = 491;

constexpr float kRadToDeg = 57.2957795f;

float slotAsFloat(int32_t raw) {
    float f = 0.0f;
    std::memcpy(&f, &raw, sizeof(f));
    return f;
}

bool validateHorseshoesStack(const int32_t* s, size_t sz) {
    if (sz < kHorseshoesMinStackSlots) return false;
    if (s[kOffOppShoeHeader] != 2 || s[kOffPlayerShoeHeader] != 2 || s[kOffStakeCount] != 2) {
        return false;
    }
    float stakeDist = slotAsFloat(s[kOffStakeDistance]);
    return (stakeDist > 4.0f && stakeDist < 30.0f);
}

float minValidDistance(float d0, float d1) {
    bool v0 = (d0 >= 0.0f && d0 < 50.0f);
    bool v1 = (d1 >= 0.0f && d1 < 50.0f);
    if (v0 && v1) return std::min(d0, d1);
    if (v0) return d0;
    if (v1) return d1;
    return -1.0f;
}

std::wstring formatAngle(float deg) {
    std::wostringstream oss;
    if (deg > 0.05f) oss << L"+";
    oss << std::fixed << std::setprecision(1) << deg << L"\u00B0";
    return oss.str();
}

std::wstring formatDistanceCm(float meters) {
    if (meters < 0.0f) return L"--";
    int cm = static_cast<int>(std::lround(meters * 100.0f));
    if (cm >= 100) {
        std::wostringstream oss;
        oss << std::fixed << std::setprecision(2) << meters << L"m";
        return oss.str();
    }
    return std::to_wstring(cm) + L"cm";
}

}

bool HorseshoesGame::isEnabled(const ModConfig& cfg) const {
    return cfg.enableHorseshoes;
}

bool HorseshoesGame::poll(const RdrEngine& engine) {
    int32_t stack[kHorseshoesMinStackSlots] = {};
    if (!engine.copyScriptStack(kHorseshoesProgHash, kHorseshoesMinStackSlots, validateHorseshoesStack, stack, kHorseshoesMinStackSlots)) {
        m_state = HorseshoesState{};
        m_prevSwinging = false;
        m_releasedThisSwing = false;
        return false;
    }

    m_releaseLabel = engine.input().displayLabel(GameAction::HorseshoesRelease);

    HorseshoesState next;
    next.active = true;
    next.opponentScore = std::clamp(stack[kOffOppScore], 0, 99);
    next.playerScore = std::clamp(stack[kOffPlayerScore], 0, 99);
    next.playerTurn = (stack[kOffMatchState] == 12);
    next.totalThrowsPerTurn = std::clamp(stack[kOffPlayerThrowsPerTurn], 1, 4);
    next.throwNumber = std::clamp(stack[kOffPlayerThrowsTaken] + 1, 1, next.totalThrowsPerTurn);

    float rawSwing = slotAsFloat(stack[kOffSwingRaw]);
    float pwrNorm = slotAsFloat(stack[kOffPlayerPowerNorm]);
    if (pwrNorm < -0.05f || pwrNorm > 1.05f) {
        pwrNorm = std::clamp((rawSwing + 1.0f) * 0.5f, 0.0f, 1.0f);
    } else {
        pwrNorm = std::clamp(pwrNorm, 0.0f, 1.0f);
    }
    next.swingPowerNorm = pwrNorm;
    next.swingVelocity = slotAsFloat(stack[kOffSwingVelocity]);

    next.isSwinging = next.playerTurn && (stack[kOffSwingState] == 5);
    next.isAiming = next.playerTurn && !next.isSwinging;

    float aimRad = slotAsFloat(stack[kOffPlayerAimRad]);
    if (std::isfinite(aimRad) && std::fabs(aimRad) < 3.2f) {
        next.aimErrorDeg = aimRad * kRadToDeg;
    }

    float stakeDist = slotAsFloat(stack[kOffStakeDistance]);
    next.stakeDistanceMeters = (stakeDist > 4.0f && stakeDist < 30.0f) ? stakeDist : 11.60f;

    float refVel = (next.swingVelocity >= HorseshoesEval::kMinRingerSwingVelocity)
        ? next.swingVelocity
        : 3.10f;
    float idealCenter = HorseshoesEval::solveIdealRingerPower(next.stakeDistanceMeters, refVel);
    next.ringerCenterNorm = idealCenter;
    next.ringerMinNorm = std::clamp(idealCenter - 0.035f, 0.52f, 0.85f);
    next.ringerMaxNorm = std::clamp(idealCenter + 0.035f, next.ringerMinNorm + 0.04f, 0.92f);

    next.playerClosestMeters = minValidDistance(
        slotAsFloat(stack[kOffPlayerShoe0Dist]),
        slotAsFloat(stack[kOffPlayerShoe1Dist]));
    next.opponentClosestMeters = minValidDistance(
        slotAsFloat(stack[kOffOppShoe0Dist]),
        slotAsFloat(stack[kOffOppShoe1Dist]));

    m_state = next;
    return true;
}

void HorseshoesGame::onSecondaryHotkey(ModConfig& cfg) {
    cfg.horseshoesAutoRelease = !cfg.horseshoesAutoRelease;
    m_releasedThisSwing = false;
}

void HorseshoesGame::tickAssist(const ModConfig& cfg, bool isGameFocused, RdrEngine& engine) {
    if (!m_state.active || !m_state.playerTurn || !m_state.isSwinging) {
        m_prevSwinging = m_state.isSwinging;
        m_prevSwingPower = m_state.swingPowerNorm;
        m_armedByBackswing = false;
        m_releasedThisSwing = false;
        return;
    }

    if (m_state.swingPowerNorm <= 0.15f) {
        m_armedByBackswing = true;
    }

    if (cfg.horseshoesAutoRelease && isGameFocused && !m_releasedThisSwing) {
        if (HorseshoesEval::shouldTriggerAutoRelease(
                m_prevSwinging,
                m_state.isSwinging,
                m_armedByBackswing,
                m_prevSwingPower,
                m_state.swingPowerNorm,
                m_state.swingVelocity,
                m_state.stakeDistanceMeters,
                m_state.ringerMaxNorm)) {
            if (engine.input().triggerAction(GameAction::HorseshoesRelease)) {
                m_releasedThisSwing = true;
                m_armedByBackswing = false;
            }
        }
    }

    m_prevSwinging = m_state.isSwinging;
    m_prevSwingPower = m_state.swingPowerNorm;
}

uint64_t HorseshoesGame::stateHash(const ModConfig& cfg) const {
    uint64_t h = 0x540E500098765432ULL;
    hashMix(h, m_state.active ? 1u : 0u);
    hashMix(h, m_state.playerTurn ? 1u : 0u);
    hashMix(h, m_state.isAiming ? 1u : 0u);
    hashMix(h, m_state.isSwinging ? 1u : 0u);
    hashMix(h, static_cast<uint64_t>(m_state.playerScore));
    hashMix(h, static_cast<uint64_t>(m_state.opponentScore));
    hashMix(h, static_cast<uint64_t>(m_state.throwNumber));
    hashMix(h, static_cast<uint64_t>(std::lround(m_state.aimErrorDeg * 10.0f)));
    hashMix(h, static_cast<uint64_t>(std::lround(m_state.swingPowerNorm * 200.0f)));
    hashMix(h, static_cast<uint64_t>(std::lround(m_state.playerClosestMeters * 100.0f)));
    hashMix(h, static_cast<uint64_t>(std::lround(m_state.opponentClosestMeters * 100.0f)));
    hashMix(h, cfg.horseshoesAutoRelease ? 1u : 0u);
    for (wchar_t ch : m_releaseLabel) {
        hashMix(h, static_cast<uint64_t>(ch));
    }
    return h;
}

void HorseshoesGame::measurePanel(float scale, const ModConfig& cfg, float& outW, float& outH) const {
    (void)cfg;
    const float pad = 12.0f * scale;
    const float headerH = 34.0f * scale;
    const float scoreH = 38.0f * scale;
    const float aimH = 54.0f * scale;
    const float powerH = 54.0f * scale;
    const float optH = 28.0f * scale;
    const float footerH = 38.0f * scale;
    const float gap = 8.0f * scale;

    outW = 420.0f * scale;
    outH = headerH + pad + scoreH + gap + aimH + gap + powerH + gap + optH + gap + footerH + pad;
}

void HorseshoesGame::render(
    Graphics& g,
    float panelW,
    float panelH,
    float scale,
    const ModConfig& cfg,
    const I18n& i18n,
    const Theme& theme) const
{
    const ThemePalette& pal = theme.palette();
    const float pad = 12.0f * scale;
    const float headerH = 34.0f * scale;
    const float scoreH = 38.0f * scale;
    const float aimH = 54.0f * scale;
    const float powerH = 54.0f * scale;
    const float optH = 28.0f * scale;
    const float footerH = 38.0f * scale;
    const float gap = 8.0f * scale;
    const float innerW = panelW - pad * 2.0f;

    std::wstring hk = i18n.get(cfg.horseshoesAutoRelease ? "horseshoes.hotkey_assist_on" : "horseshoes.hotkey_assist_off");
    drawPanelFrame(g, panelW, panelH, headerH, pad, scale, pal, i18n.get("horseshoes.title"), hk);

    FontFamily uiFam(L"Segoe UI");
    Font lblFont(&uiFam, 11.0f * scale, FontStyleBold, UnitPixel);
    Font subFont(&uiFam, 10.0f * scale, FontStyleRegular, UnitPixel);
    Font verdictFont(&uiFam, 12.0f * scale, FontStyleBold, UnitPixel);

    SolidBrush primaryBr(toGdiColor(pal.textPrimary));
    SolidBrush secondaryBr(toGdiColor(pal.textSecondary));
    SolidBrush mutedBr(toGdiColor(pal.textMuted));
    SolidBrush accentBr(toGdiColor(pal.textAccent));
    SolidBrush winBr(toGdiColor(pal.badgeWinText));

    StringFormat sfLeft;
    sfLeft.SetAlignment(StringAlignmentNear);
    sfLeft.SetLineAlignment(StringAlignmentCenter);
    sfLeft.SetFormatFlags(StringFormatFlagsNoWrap);

    StringFormat sfRight;
    sfRight.SetAlignment(StringAlignmentFar);
    sfRight.SetLineAlignment(StringAlignmentCenter);
    sfRight.SetFormatFlags(StringFormatFlagsNoWrap);

    StringFormat sfCenter;
    sfCenter.SetAlignment(StringAlignmentCenter);
    sfCenter.SetLineAlignment(StringAlignmentCenter);
    sfCenter.SetFormatFlags(StringFormatFlagsNoWrap);

    float curY = headerH + pad;

    SolidBrush sBr(toGdiColor(pal.boardBg));
    g.FillRectangle(&sBr, pad, curY, innerW, scoreH);
    Pen sPen(toGdiColor(pal.boardBorder), 1.0f);
    g.DrawRectangle(&sPen, pad, curY, innerW, scoreH);

    std::wstring scoreLine = i18n.get("horseshoes.score_prefix")
                           + std::to_wstring(m_state.playerScore) + L" - "
                           + std::to_wstring(m_state.opponentScore)
                           + L"   |   " + i18n.get("horseshoes.throw_prefix")
                           + std::to_wstring(m_state.throwNumber) + L"/"
                           + std::to_wstring(std::max(1, m_state.totalThrowsPerTurn));
    RectF slRc(pad + 8.0f * scale, curY + 2.0f * scale, innerW - 16.0f * scale, 18.0f * scale);
    g.DrawString(scoreLine.c_str(), -1, &lblFont, slRc, &sfLeft, &primaryBr);

    std::wstring distLine = i18n.get("horseshoes.closest_you") + formatDistanceCm(m_state.playerClosestMeters)
                          + L"   |   " + i18n.get("horseshoes.closest_opp") + formatDistanceCm(m_state.opponentClosestMeters);
    RectF dlRc(pad + 8.0f * scale, curY + 20.0f * scale, innerW - 16.0f * scale, 16.0f * scale);
    g.DrawString(distLine.c_str(), -1, &subFont, dlRc, &sfLeft, &secondaryBr);

    curY += scoreH + gap;

    HorseshoeAimStatus aimStatus = HorseshoesEval::classifyAim(m_state.aimErrorDeg, m_state.aimToleranceDeg);
    bool aligned = (aimStatus == HorseshoeAimStatus::Aligned);

    SolidBrush aBr(toGdiColor(pal.rowBg));
    g.FillRectangle(&aBr, pad, curY, innerW, aimH);
    Pen aPen(toGdiColor(aligned ? pal.footerWinBorder : pal.rowBorder), 1.0f);
    g.DrawRectangle(&aPen, pad, curY, innerW, aimH);

    RectF alRc(pad + 8.0f * scale, curY + 4.0f * scale, innerW * 0.50f, 18.0f * scale);
    g.DrawString(i18n.get("horseshoes.aim_label").c_str(), -1, &lblFont, alRc, &sfLeft, &secondaryBr);

    std::wstring aimTxt = formatAngle(m_state.aimErrorDeg) + L"  "
                        + i18n.get(aligned ? "horseshoes.aim_aligned"
                                           : (aimStatus == HorseshoeAimStatus::AimRight ? "horseshoes.aim_left"
                                                                                        : "horseshoes.aim_right"));
    RectF avRc(pad + innerW * 0.40f, curY + 4.0f * scale, innerW * 0.60f - 8.0f * scale, 18.0f * scale);
    g.DrawString(aimTxt.c_str(), -1, &lblFont, avRc, &sfRight, aligned ? &winBr : &accentBr);

    float aimNorm = HorseshoesEval::aimErrorToMeterNorm(m_state.aimErrorDeg, 15.0f);
    float tolNorm = m_state.aimToleranceDeg / 30.0f;
    drawTargetMeter(g, pal, pad + 10.0f * scale, curY + 28.0f * scale, innerW - 20.0f * scale, 16.0f * scale,
                    scale, aimNorm, 0.5f - tolNorm, 0.5f + tolNorm, aligned);

    curY += aimH + gap;

    HorseshoePowerStatus pwrStatus = HorseshoesEval::classifyPower(
        m_state.isSwinging, m_state.swingPowerNorm, m_state.swingVelocity, m_state.ringerMinNorm, m_state.ringerMaxNorm);
    bool inRinger = (pwrStatus == HorseshoePowerStatus::Ringer);

    SolidBrush pBr(toGdiColor(pal.rowBg));
    g.FillRectangle(&pBr, pad, curY, innerW, powerH);
    Pen pPen(toGdiColor(inRinger ? pal.footerWinBorder : pal.rowBorder), 1.0f);
    g.DrawRectangle(&pPen, pad, curY, innerW, powerH);

    RectF plRc(pad + 8.0f * scale, curY + 4.0f * scale, innerW * 0.52f, 18.0f * scale);
    g.DrawString(i18n.get("horseshoes.power_label").c_str(), -1, &lblFont, plRc, &sfLeft, &secondaryBr);

    const char* pwrKey = "horseshoes.power_idle";
    if (pwrStatus == HorseshoePowerStatus::BuildSwing) pwrKey = "horseshoes.power_build";
    else if (pwrStatus == HorseshoePowerStatus::Short) pwrKey = "horseshoes.power_short";
    else if (pwrStatus == HorseshoePowerStatus::Ringer) pwrKey = "horseshoes.power_ringer";
    else if (pwrStatus == HorseshoePowerStatus::Long) pwrKey = "horseshoes.power_long";
    RectF pvRc(pad + innerW * 0.45f, curY + 4.0f * scale, innerW * 0.55f - 8.0f * scale, 18.0f * scale);
    g.DrawString(i18n.get(pwrKey).c_str(), -1, &lblFont, pvRc, &sfRight,
                 inRinger ? &winBr : (m_state.isSwinging ? &accentBr : &mutedBr));

    drawTargetMeter(g, pal, pad + 10.0f * scale, curY + 28.0f * scale, innerW - 20.0f * scale, 16.0f * scale,
                    scale, m_state.swingPowerNorm, m_state.ringerMinNorm, m_state.ringerMaxNorm, inRinger);

    curY += powerH + gap;

    std::wstring autoLabel = i18n.get("horseshoes.auto_release_label");
    if (!m_releaseLabel.empty() && m_releaseLabel != L"?") {
        autoLabel += L" (" + m_releaseLabel + L")";
    }
    drawCheckboxRow(g, pal, pad, curY, innerW, optH, scale, cfg.horseshoesAutoRelease, autoLabel, L"[F6]");

    curY += optH + gap;

    ThemeColor fBg = pal.footerNeutralBg;
    ThemeColor fBd = pal.footerNeutralBorder;
    std::wstring verdict = i18n.get("horseshoes.status.waiting");
    if (m_state.playerTurn) {
        if (inRinger) {
            fBg = pal.footerWinBg;
            fBd = pal.footerWinBorder;
            verdict = i18n.get("horseshoes.power_ringer");
        } else if (cfg.horseshoesAutoRelease) {
            fBg = pal.footerWinBg;
            fBd = pal.footerWinBorder;
            verdict = i18n.get("horseshoes.status.auto_armed");
        } else if (m_state.isSwinging) {
            verdict = i18n.get("horseshoes.status.swinging");
        } else if (m_state.isAiming) {
            verdict = i18n.get("horseshoes.status.aiming");
        }
    }

    SolidBrush fBr(toGdiColor(fBg));
    g.FillRectangle(&fBr, pad, curY, innerW, footerH);
    Pen fPen(toGdiColor(fBd), 1.0f);
    g.DrawRectangle(&fPen, pad, curY, innerW, footerH);

    RectF vRc(pad + 8.0f * scale, curY + 3.0f * scale, innerW - 16.0f * scale, 18.0f * scale);
    g.DrawString(verdict.c_str(), -1, &verdictFont, vRc, &sfCenter, &primaryBr);

    RectF tipRc(pad + 8.0f * scale, curY + 21.0f * scale, innerW - 16.0f * scale, 14.0f * scale);
    g.DrawString(i18n.get("horseshoes.footer_tip").c_str(), -1, &subFont, tipRc, &sfCenter, &secondaryBr);
}
