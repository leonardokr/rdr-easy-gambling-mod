#include "games/arm_wrestling/arm_wrestling_game.hpp"
#include "core/draw_primitives.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace {

using namespace Gdiplus;
using DrawPrimitives::drawCheckboxRow;
using DrawPrimitives::drawPanelFrame;
using DrawPrimitives::drawTargetMeter;
using DrawPrimitives::hashMix;
using DrawPrimitives::toGdiColor;

/**
 * Verified RDR1 (PC x64) Arm Wrestling script hash and stack offsets.
 */
constexpr uint32_t kArmWrestlingProgHash      = 0x3C88B74Fu;
constexpr size_t   kArmWrestlingMinStackSlots = 290;
constexpr int      kOffMainState              = 1;
constexpr int      kOffArmAngleSigned         = 35;
constexpr int      kOffOppPhaseState          = 52;
constexpr int      kOffOppStamina             = 132;
constexpr int      kOffOppMaxStamina          = 134;
constexpr int      kOffOppInvariantFive       = 139;
constexpr int      kOffPlayerStamina          = 186;
constexpr int      kOffPlayerMaxStamina       = 188;
constexpr int      kOffPlayerInvariantFive    = 193;
constexpr int      kOffArmPositionNorm        = 271;

float slotAsFloat(int32_t raw) {
    float f = 0.0f;
    std::memcpy(&f, &raw, sizeof(f));
    return f;
}

bool validateArmWrestlingStack(const int32_t* s, size_t sz) {
    if (sz < kArmWrestlingMinStackSlots) return false;
    float oppMax = slotAsFloat(s[kOffOppMaxStamina]);
    float plrMax = slotAsFloat(s[kOffPlayerMaxStamina]);
    return (oppMax > 0.95f && oppMax < 1.05f &&
            plrMax > 0.95f && plrMax < 1.05f &&
            s[kOffOppInvariantFive] == 5 &&
            s[kOffPlayerInvariantFive] == 5);
}

std::wstring formatPercent(float norm) {
    int pct = static_cast<int>(std::lround(std::clamp(norm, 0.0f, 1.0f) * 100.0f));
    return std::to_wstring(pct) + L"%";
}

}

bool ArmWrestlingGame::isEnabled(const ModConfig& cfg) const {
    return cfg.enableArmWrestling;
}

bool ArmWrestlingGame::poll(const RdrEngine& engine) {
    int32_t stack[kArmWrestlingMinStackSlots] = {};
    if (!engine.copyScriptStack(kArmWrestlingProgHash, kArmWrestlingMinStackSlots, validateArmWrestlingStack, stack, kArmWrestlingMinStackSlots)) {
        m_state = ArmWrestlingState{};
        return false;
    }

    m_wrestleLabel = engine.input().displayLabel(GameAction::ArmWrestlingWrestle);

    ArmWrestlingState next;
    next.active = true;
    next.matchLive = (stack[kOffMainState] == 6);

    float armAngle = slotAsFloat(stack[kOffArmAngleSigned]);
    float armNorm = slotAsFloat(stack[kOffArmPositionNorm]);
    if (std::isfinite(armAngle) && std::fabs(armAngle) <= 1.05f) {
        next.armProgress = std::clamp(armAngle, -1.0f, 1.0f);
    } else if (std::isfinite(armNorm) && armNorm >= -0.05f && armNorm <= 1.05f) {
        next.armProgress = std::clamp(armNorm * 2.0f - 1.0f, -1.0f, 1.0f);
    }

    float plrStam = slotAsFloat(stack[kOffPlayerStamina]);
    float oppStam = slotAsFloat(stack[kOffOppStamina]);
    next.playerStamina = std::isfinite(plrStam) ? std::clamp(plrStam, 0.0f, 1.0f) : 1.0f;
    next.opponentStamina = std::isfinite(oppStam) ? std::clamp(oppStam, 0.0f, 1.0f) : 1.0f;

    int oppPhase = stack[kOffOppPhaseState];
    next.opponentPushing = next.matchLive && (oppPhase == 0) && (next.opponentStamina > 0.22f);
    next.slamWindowOpen = next.matchLive && (next.armProgress >= 0.72f);

    if (!next.matchLive) {
        m_rechargingStamina = false;
    } else {
        m_rechargingStamina = ArmWrestlingEval::updateRechargeLatch(m_rechargingStamina, next.playerStamina);
    }
    next.rechargingStamina = m_rechargingStamina;

    m_state = std::move(next);
    return true;
}

void ArmWrestlingGame::onSecondaryHotkey(ModConfig& cfg) {
    cfg.armWrestlingAutoWrestle = !cfg.armWrestlingAutoWrestle;
    m_lastPulseMs = 0;
}

void ArmWrestlingGame::tickAssist(const ModConfig& cfg, bool isGameFocused, RdrEngine& engine) {
    if (!cfg.armWrestlingAutoWrestle || !isGameFocused || !m_state.active || !m_state.matchLive) {
        if (m_wasHolding) {
            engine.input().clearHeldAction();
            m_wasHolding = false;
        }
        return;
    }

    ArmWrestlingTactic tactic = ArmWrestlingEval::classifyTactic(m_state);
    if (tactic == ArmWrestlingTactic::HoldDefend) {
        if (!m_wasHolding) {
            engine.input().setHeldAction(GameAction::ArmWrestlingWrestle, true);
            m_wasHolding = true;
        }
        return;
    }

    if (m_wasHolding) {
        engine.input().clearHeldAction();
        m_wasHolding = false;
    }

    if (tactic == ArmWrestlingTactic::PushNow || tactic == ArmWrestlingTactic::SlamFinish) {
        uint64_t now = GetTickCount64();
        uint64_t interval = ArmWrestlingEval::recommendedMashIntervalMs(m_state);
        if (now - m_lastPulseMs >= interval) {
            GameAction act = GameAction::ArmWrestlingWrestle;
            if (tactic == ArmWrestlingTactic::SlamFinish) {
                act = m_slamToggle ? GameAction::ArmWrestlingSlam : GameAction::ArmWrestlingWrestle;
                m_slamToggle = !m_slamToggle;
            }
            if (engine.input().triggerAction(act)) {
                m_lastPulseMs = now;
            }
        }
    }
}

uint64_t ArmWrestlingGame::stateHash(const ModConfig& cfg) const {
    uint64_t h = 0xA417000012345678ULL;
    hashMix(h, m_state.active ? 1u : 0u);
    hashMix(h, m_state.matchLive ? 1u : 0u);
    hashMix(h, m_state.opponentPushing ? 1u : 0u);
    hashMix(h, m_state.slamWindowOpen ? 1u : 0u);
    hashMix(h, static_cast<uint64_t>(std::lround(m_state.armProgress * 100.0f)));
    hashMix(h, static_cast<uint64_t>(std::lround(m_state.playerStamina * 100.0f)));
    hashMix(h, static_cast<uint64_t>(std::lround(m_state.opponentStamina * 100.0f)));
    hashMix(h, cfg.armWrestlingAutoWrestle ? 1u : 0u);
    for (wchar_t ch : m_wrestleLabel) {
        hashMix(h, static_cast<uint64_t>(ch));
    }
    return h;
}

void ArmWrestlingGame::measurePanel(float scale, const ModConfig& cfg, float& outW, float& outH) const {
    (void)cfg;
    const float pad = 12.0f * scale;
    const float headerH = 34.0f * scale;
    const float armH = 54.0f * scale;
    const float stamH = 74.0f * scale;
    const float optH = 28.0f * scale;
    const float footerH = 38.0f * scale;
    const float gap = 8.0f * scale;

    outW = 420.0f * scale;
    outH = headerH + pad + armH + gap + stamH + gap + optH + gap + footerH + pad;
}

void ArmWrestlingGame::render(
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
    const float armH = 54.0f * scale;
    const float stamH = 74.0f * scale;
    const float optH = 28.0f * scale;
    const float footerH = 38.0f * scale;
    const float gap = 8.0f * scale;
    const float innerW = panelW - pad * 2.0f;

    std::wstring hk = i18n.get(cfg.armWrestlingAutoWrestle ? "arm_wrestling.hotkey_assist_on" : "arm_wrestling.hotkey_assist_off");
    drawPanelFrame(g, panelW, panelH, headerH, pad, scale, pal, i18n.get("arm_wrestling.title"), hk);

    FontFamily uiFam(L"Segoe UI");
    Font lblFont(&uiFam, 11.0f * scale, FontStyleBold, UnitPixel);
    Font subFont(&uiFam, 10.0f * scale, FontStyleRegular, UnitPixel);
    Font verdictFont(&uiFam, 12.0f * scale, FontStyleBold, UnitPixel);

    SolidBrush primaryBr(toGdiColor(pal.textPrimary));
    SolidBrush secondaryBr(toGdiColor(pal.textSecondary));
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
    ArmWrestlingTactic tactic = ArmWrestlingEval::classifyTactic(m_state);
    float armNorm = ArmWrestlingEval::armProgressToMeterNorm(m_state.armProgress);

    SolidBrush aBr(toGdiColor(pal.boardBg));
    g.FillRectangle(&aBr, pad, curY, innerW, armH);
    Pen aPen(toGdiColor(pal.boardBorder), 1.0f);
    g.DrawRectangle(&aPen, pad, curY, innerW, armH);

    RectF alRc(pad + 8.0f * scale, curY + 4.0f * scale, innerW * 0.55f, 18.0f * scale);
    g.DrawString(i18n.get("arm_wrestling.arm_label").c_str(), -1, &lblFont, alRc, &sfLeft, &primaryBr);

    std::wstring phaseTxt = i18n.get(m_state.opponentPushing ? "arm_wrestling.opp_pushing" : "arm_wrestling.opp_resting");
    RectF phRc(pad + innerW * 0.45f, curY + 4.0f * scale, innerW * 0.55f - 8.0f * scale, 18.0f * scale);
    g.DrawString(phaseTxt.c_str(), -1, &lblFont, phRc, &sfRight, m_state.opponentPushing ? &accentBr : &winBr);

    drawTargetMeter(g, pal, pad + 10.0f * scale, curY + 28.0f * scale, innerW - 20.0f * scale, 16.0f * scale,
                    scale, armNorm, 0.89f, 1.0f, armNorm >= 0.89f);

    curY += armH + gap;

    SolidBrush sBr(toGdiColor(pal.rowBg));
    g.FillRectangle(&sBr, pad, curY, innerW, stamH);
    Pen sPen(toGdiColor(pal.rowBorder), 1.0f);
    g.DrawRectangle(&sPen, pad, curY, innerW, stamH);

    RectF psLblRc(pad + 8.0f * scale, curY + 4.0f * scale, innerW * 0.60f, 16.0f * scale);
    g.DrawString(i18n.get("arm_wrestling.your_stamina").c_str(), -1, &lblFont, psLblRc, &sfLeft, &secondaryBr);
    RectF psValRc(pad + innerW * 0.60f, curY + 4.0f * scale, innerW * 0.40f - 8.0f * scale, 16.0f * scale);
    g.DrawString(formatPercent(m_state.playerStamina).c_str(), -1, &lblFont, psValRc, &sfRight,
                 m_state.playerStamina >= 0.30f ? &winBr : &accentBr);
    drawTargetMeter(g, pal, pad + 10.0f * scale, curY + 22.0f * scale, innerW - 20.0f * scale, 10.0f * scale,
                    scale, m_state.playerStamina, 0.25f, 1.0f, m_state.playerStamina >= 0.25f);

    RectF osLblRc(pad + 8.0f * scale, curY + 39.0f * scale, innerW * 0.60f, 16.0f * scale);
    g.DrawString(i18n.get("arm_wrestling.opp_stamina").c_str(), -1, &lblFont, osLblRc, &sfLeft, &secondaryBr);
    RectF osValRc(pad + innerW * 0.60f, curY + 39.0f * scale, innerW * 0.40f - 8.0f * scale, 16.0f * scale);
    g.DrawString(formatPercent(m_state.opponentStamina).c_str(), -1, &lblFont, osValRc, &sfRight, &primaryBr);
    drawTargetMeter(g, pal, pad + 10.0f * scale, curY + 57.0f * scale, innerW - 20.0f * scale, 10.0f * scale,
                    scale, m_state.opponentStamina, 0.0f, 0.25f, m_state.opponentStamina <= 0.25f);

    curY += stamH + gap;

    std::wstring autoLabel = i18n.get("arm_wrestling.auto_wrestle_label");
    if (!m_wrestleLabel.empty() && m_wrestleLabel != L"?") {
        autoLabel += L" (" + m_wrestleLabel + L")";
    }
    drawCheckboxRow(g, pal, pad, curY, innerW, optH, scale, cfg.armWrestlingAutoWrestle, autoLabel, L"[F6]");

    curY += optH + gap;

    ThemeColor fBg = pal.footerNeutralBg;
    ThemeColor fBd = pal.footerNeutralBorder;
    std::wstring verdict = i18n.get("arm_wrestling.status.waiting");
    if (cfg.armWrestlingAutoWrestle && m_state.matchLive) {
        fBg = pal.footerWinBg;
        fBd = pal.footerWinBorder;
        verdict = i18n.get("arm_wrestling.status.auto_active");
    } else if (tactic == ArmWrestlingTactic::SlamFinish) {
        fBg = pal.footerWinBg;
        fBd = pal.footerWinBorder;
        verdict = i18n.get("arm_wrestling.status.slam");
    } else if (tactic == ArmWrestlingTactic::PushNow) {
        fBg = pal.footerWinBg;
        fBd = pal.footerWinBorder;
        verdict = i18n.get("arm_wrestling.status.push");
    } else if (tactic == ArmWrestlingTactic::HoldDefend) {
        verdict = i18n.get("arm_wrestling.status.hold");
    }

    SolidBrush fBr(toGdiColor(fBg));
    g.FillRectangle(&fBr, pad, curY, innerW, footerH);
    Pen fPen(toGdiColor(fBd), 1.0f);
    g.DrawRectangle(&fPen, pad, curY, innerW, footerH);

    RectF vRc(pad + 8.0f * scale, curY + 3.0f * scale, innerW - 16.0f * scale, 18.0f * scale);
    g.DrawString(verdict.c_str(), -1, &verdictFont, vRc, &sfCenter, &primaryBr);

    RectF tipRc(pad + 8.0f * scale, curY + 21.0f * scale, innerW - 16.0f * scale, 14.0f * scale);
    g.DrawString(i18n.get("arm_wrestling.footer_tip").c_str(), -1, &subFont, tipRc, &sfCenter, &secondaryBr);
}
