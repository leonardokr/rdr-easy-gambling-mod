#include "games/five_finger_fillet/fillet_game.hpp"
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
using DrawPrimitives::drawKeyBadge;
using DrawPrimitives::drawPanelFrame;
using DrawPrimitives::drawTargetMeter;
using DrawPrimitives::hashMix;
using DrawPrimitives::toGdiColor;

/**
 * Verified RDR1 (PC x64) Five Finger Fillet script hash and stack offsets.
 */
constexpr uint32_t kFilletProgHash       = 0xF7C5122Au;
constexpr size_t   kFilletMinStackSlots  = 800;
constexpr int      kOffMainState         = 1;
constexpr int      kOffRoundStartClock   = 64;
constexpr int      kOffPlayerActiveFlag  = 67;
constexpr int      kOffScriptClock       = 143;
constexpr int      kOffDifficultyTier    = 206;
constexpr int      kOffTotalLaps         = 234;
constexpr int      kOffRoundTimeA        = 236;
constexpr int      kOffRoundTimeB        = 238;
constexpr int      kOffCurrentStep       = 282;
constexpr int      kOffCurrentLap        = 347;
constexpr int      kOffTableHeader       = 349;
constexpr int      kOffTableBase         = 351;
constexpr int      kTableEntryStride     = 12;
constexpr int      kOffStabIdxHeader     = 759;
constexpr int      kOffStabIdxBase       = 761;

struct KeyColors {
    Color fill;
    Color border;
};

KeyColors colorsForButton(FilletButton btn) {
    switch (btn) {
        case FilletButton::Key1:
            return { Color(235, 34, 128, 68), Color(255, 110, 231, 155) };
        case FilletButton::Key2:
            return { Color(235, 168, 42, 42), Color(255, 252, 129, 129) };
        case FilletButton::Key3:
            return { Color(235, 38, 92, 174), Color(255, 125, 196, 255) };
        case FilletButton::Key4:
            return { Color(235, 174, 126, 24), Color(255, 253, 224, 96) };
        default:
            return { Color(200, 60, 64, 72), Color(255, 140, 145, 156) };
    }
}

float slotAsFloat(int32_t raw) {
    float f = 0.0f;
    std::memcpy(&f, &raw, sizeof(f));
    return f;
}

bool validateFilletStack(const int32_t* s, size_t sz) {
    if (sz < kFilletMinStackSlots) return false;
    return (s[kOffTableHeader] == 34 && s[kOffStabIdxHeader] == 11);
}

std::wstring formatSeconds(float sec) {
    std::wostringstream oss;
    oss << std::fixed << std::setprecision(1) << std::max(0.0f, sec) << L"s";
    return oss.str();
}

}

GameAction FiveFingerFilletGame::actionForButton(FilletButton btn) {
    switch (btn) {
        case FilletButton::Key1: return GameAction::FilletButtonA;
        case FilletButton::Key2: return GameAction::FilletButtonB;
        case FilletButton::Key3: return GameAction::FilletButtonC;
        case FilletButton::Key4: return GameAction::FilletButtonD;
        default:                 return GameAction::FilletButtonA;
    }
}

std::wstring FiveFingerFilletGame::labelForButton(FilletButton btn) const {
    switch (btn) {
        case FilletButton::Key1: return m_keyLabels[0];
        case FilletButton::Key2: return m_keyLabels[1];
        case FilletButton::Key3: return m_keyLabels[2];
        case FilletButton::Key4: return m_keyLabels[3];
        default:                 return L"?";
    }
}

bool FiveFingerFilletGame::isEnabled(const ModConfig& cfg) const {
    return cfg.enableFiveFingerFillet;
}

bool FiveFingerFilletGame::poll(const RdrEngine& engine) {
    int32_t stack[kFilletMinStackSlots] = {};
    if (!engine.copyScriptStack(kFilletProgHash, kFilletMinStackSlots, validateFilletStack, stack, kFilletMinStackSlots)) {
        m_state = FilletState{};
        return false;
    }

    m_keyLabels[0] = engine.input().displayLabel(GameAction::FilletButtonA);
    m_keyLabels[1] = engine.input().displayLabel(GameAction::FilletButtonB);
    m_keyLabels[2] = engine.input().displayLabel(GameAction::FilletButtonC);
    m_keyLabels[3] = engine.input().displayLabel(GameAction::FilletButtonD);

    FilletState next;
    next.active = true;
    next.roundNumber = std::clamp(stack[kOffDifficultyTier], 1, 3);
    next.totalRounds = 3;
    next.playerTurn = (stack[kOffMainState] == 6);
    next.roundActive = next.playerTurn && (stack[kOffPlayerActiveFlag] != 0);
    next.totalLaps = std::clamp(stack[kOffTotalLaps], 1, 8);
    next.currentLap = std::clamp(stack[kOffCurrentLap] - 1, 0, next.totalLaps - 1);
    m_rawStep = stack[kOffCurrentStep];
    next.currentStep = std::clamp(m_rawStep, 0, 10);

    float timeA = slotAsFloat(stack[kOffRoundTimeA]);
    float timeB = slotAsFloat(stack[kOffRoundTimeB]);
    float timeLimit = (timeA > 1.0f && timeA < 60.0f) ? timeA
                    : ((timeB > 1.0f && timeB < 60.0f) ? timeB : 8.0f);
    next.timeLimitSec = timeLimit;

    float clockNow = slotAsFloat(stack[kOffScriptClock]);
    float startClock = slotAsFloat(stack[kOffRoundStartClock]);
    float elapsed = (clockNow >= startClock && (clockNow - startClock) < 120.0f) ? (clockNow - startClock) : 0.0f;
    next.timeRemainingSec = next.roundActive ? std::max(0.0f, timeLimit - elapsed) : timeLimit;

    int tierCol = next.roundNumber;
    next.sequence.reserve(10);
    for (int i = 0; i < 10; ++i) {
        int entryIdx = stack[kOffStabIdxBase + i * 2];
        if (entryIdx < 0 || entryIdx >= 34) {
            next.sequence.push_back(FilletButton::Key1);
            continue;
        }
        int rawCode = stack[kOffTableBase + entryIdx * kTableEntryStride + 4 + tierCol * 2];
        FilletButton btn = FilletEval::mapScriptCode(rawCode);
        next.sequence.push_back(btn == FilletButton::None ? FilletButton::Key1 : btn);
    }

    m_state = std::move(next);
    return true;
}

void FiveFingerFilletGame::onSecondaryHotkey(ModConfig& cfg) {
    cfg.filletAutoPress = !cfg.filletAutoPress;
    m_lastPressedAbsoluteStep = -1;
    m_observedAbsStep = -1;
}

void FiveFingerFilletGame::tickAssist(const ModConfig& cfg, bool isGameFocused, RdrEngine& engine) {
    uint64_t now = GetTickCount64();
    if (!cfg.filletAutoPress || !isGameFocused || !m_state.active || !m_state.playerTurn || !m_state.roundActive) {
        m_lastPressedAbsoluteStep = -1;
        m_observedAbsStep = -1;
        return;
    }

    if (m_rawStep < 0 || m_rawStep > 10) {
        return;
    }

    auto queue = FilletEval::buildUpcomingQueue(m_state, 1);
    if (queue.empty()) return;

    int stepsPerLap = std::max(1, static_cast<int>(m_state.sequence.size())) + 1;
    int absStep = std::max(0, m_state.currentLap) * stepsPerLap + m_rawStep;

    if (absStep != m_observedAbsStep) {
        m_observedAbsStep = absStep;
        m_stepEnteredTickMs = now;
    }

    uint64_t minDelay = (m_rawStep == 0 && m_lastPressedAbsoluteStep < 0)
        ? 40u
        : FilletEval::recommendedAutoPressDelayMs(m_state);
    bool stepChanged = (absStep != m_lastPressedAbsoluteStep);
    bool readySinceStep = (now - m_stepEnteredTickMs) >= minDelay;
    bool retryDue = (now - m_lastPressTickMs) >= 340;

    if ((stepChanged && readySinceStep) || retryDue) {
        if (engine.input().triggerAction(actionForButton(queue[0]))) {
            m_lastPressedAbsoluteStep = absStep;
            m_lastPressTickMs = now;
        }
    }
}

uint64_t FiveFingerFilletGame::stateHash(const ModConfig& cfg) const {
    uint64_t h = 0xF111E70012345678ULL;
    hashMix(h, m_state.active ? 1u : 0u);
    hashMix(h, m_state.playerTurn ? 1u : 0u);
    hashMix(h, m_state.roundActive ? 1u : 0u);
    hashMix(h, static_cast<uint64_t>(m_state.roundNumber));
    hashMix(h, static_cast<uint64_t>(m_state.currentLap));
    hashMix(h, static_cast<uint64_t>(m_state.totalLaps));
    hashMix(h, static_cast<uint64_t>(m_state.currentStep));
    hashMix(h, static_cast<uint64_t>(std::lround(m_state.timeRemainingSec * 10.0f)));
    hashMix(h, cfg.filletAutoPress ? 1u : 0u);
    for (const auto& lbl : m_keyLabels) {
        for (wchar_t ch : lbl) {
            hashMix(h, static_cast<uint64_t>(ch));
        }
        hashMix(h, 0xFFu);
    }
    for (FilletButton b : m_state.sequence) {
        hashMix(h, static_cast<uint64_t>(static_cast<int>(b) + 10));
    }
    return h;
}

void FiveFingerFilletGame::measurePanel(float scale, const ModConfig& cfg, float& outW, float& outH) const {
    (void)cfg;
    const float pad = 12.0f * scale;
    const float headerH = 34.0f * scale;
    const float infoH = 44.0f * scale;
    const float queueH = 82.0f * scale;
    const float optH = 28.0f * scale;
    const float footerH = 38.0f * scale;
    const float gap = 8.0f * scale;

    outW = 420.0f * scale;
    outH = headerH + pad + infoH + gap + queueH + gap + optH + gap + footerH + pad;
}

void FiveFingerFilletGame::render(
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
    const float infoH = 44.0f * scale;
    const float queueH = 82.0f * scale;
    const float optH = 28.0f * scale;
    const float footerH = 38.0f * scale;
    const float gap = 8.0f * scale;
    const float innerW = panelW - pad * 2.0f;

    std::wstring hk = i18n.get(cfg.filletAutoPress ? "fillet.hotkey_assist_on" : "fillet.hotkey_assist_off");
    drawPanelFrame(g, panelW, panelH, headerH, pad, scale, pal, i18n.get("fillet.title"), hk);

    FontFamily uiFam(L"Segoe UI");
    Font lblFont(&uiFam, 11.0f * scale, FontStyleBold, UnitPixel);
    Font subFont(&uiFam, 10.0f * scale, FontStyleRegular, UnitPixel);
    Font verdictFont(&uiFam, 12.0f * scale, FontStyleBold, UnitPixel);

    SolidBrush primaryBr(toGdiColor(pal.textPrimary));
    SolidBrush secondaryBr(toGdiColor(pal.textSecondary));
    SolidBrush mutedBr(toGdiColor(pal.textMuted));
    SolidBrush accentBr(toGdiColor(pal.textAccent));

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

    SolidBrush infoBr(toGdiColor(pal.boardBg));
    g.FillRectangle(&infoBr, pad, curY, innerW, infoH);
    Pen infoPen(toGdiColor(pal.boardBorder), 1.0f);
    g.DrawRectangle(&infoPen, pad, curY, innerW, infoH);

    std::wstring leftMeta = i18n.get("fillet.round_prefix") + std::to_wstring(m_state.roundNumber)
                          + L"/" + std::to_wstring(std::max(1, m_state.totalRounds))
                          + L"   |   " + i18n.get("fillet.lap_prefix")
                          + std::to_wstring(std::min(m_state.currentLap + 1, std::max(1, m_state.totalLaps)))
                          + L"/" + std::to_wstring(std::max(1, m_state.totalLaps));
    RectF lmRc(pad + 8.0f * scale, curY + 2.0f * scale, innerW * 0.68f, 20.0f * scale);
    g.DrawString(leftMeta.c_str(), -1, &lblFont, lmRc, &sfLeft, &primaryBr);

    std::wstring timeStr = i18n.get("fillet.time_prefix") + formatSeconds(m_state.timeRemainingSec);
    RectF tmRc(pad + innerW * 0.62f, curY + 2.0f * scale, innerW * 0.38f - 8.0f * scale, 20.0f * scale);
    g.DrawString(timeStr.c_str(), -1, &lblFont, tmRc, &sfRight, &accentBr);

    float timeNorm = FilletEval::normalizedTimeRemaining(m_state);
    drawTargetMeter(g, pal, pad + 8.0f * scale, curY + 26.0f * scale, innerW - 16.0f * scale, 10.0f * scale,
                    scale, timeNorm, 0.25f, 1.0f, timeNorm >= 0.25f);

    curY += infoH + gap;

    SolidBrush qBr(toGdiColor(pal.rowBg));
    g.FillRectangle(&qBr, pad, curY, innerW, queueH);
    Pen qPen(toGdiColor(pal.rowBorder), 1.0f);
    g.DrawRectangle(&qPen, pad, curY, innerW, queueH);

    auto queue = FilletEval::buildUpcomingQueue(m_state, 6);
    if (!m_state.roundActive || queue.empty()) {
        RectF waitRc(pad + 10.0f * scale, curY, innerW - 20.0f * scale, queueH);
        g.DrawString(i18n.get("fillet.waiting").c_str(), -1, &subFont, waitRc, &sfCenter, &mutedBr);
    } else {
        float bigSize = 52.0f * scale;
        float smallSize = 36.0f * scale;
        float bigX = pad + 14.0f * scale;
        float bigY = curY + 22.0f * scale;

        RectF nowLblRc(bigX, curY + 4.0f * scale, bigSize, 15.0f * scale);
        g.DrawString(i18n.get("fillet.now_label").c_str(), -1, &subFont, nowLblRc, &sfCenter, &accentBr);

        KeyColors curCol = colorsForButton(queue[0]);
        drawKeyBadge(g, pal, bigX, bigY, bigSize, scale, labelForButton(queue[0]), curCol.fill, curCol.border, true);

        float nextStartX = bigX + bigSize + 24.0f * scale;
        RectF nextLblRc(nextStartX, curY + 4.0f * scale, innerW - (nextStartX - pad) - 8.0f * scale, 15.0f * scale);
        g.DrawString(i18n.get("fillet.next_label").c_str(), -1, &subFont, nextLblRc, &sfLeft, &secondaryBr);

        RectF arrowRc(bigX + bigSize + 3.0f * scale, bigY, 18.0f * scale, bigSize);
        g.DrawString(L"\u2192", -1, &verdictFont, arrowRc, &sfCenter, &accentBr);

        float sx = nextStartX;
        float sy = bigY + (bigSize - smallSize) * 0.5f;
        for (size_t i = 1; i < queue.size(); ++i) {
            KeyColors nv = colorsForButton(queue[i]);
            drawKeyBadge(g, pal, sx, sy, smallSize, scale, labelForButton(queue[i]), nv.fill, nv.border, false);
            sx += smallSize + 8.0f * scale;
        }
    }

    curY += queueH + gap;

    drawCheckboxRow(g, pal, pad, curY, innerW, optH, scale, cfg.filletAutoPress,
                    i18n.get("fillet.auto_press_label"), L"[F6]");

    curY += optH + gap;

    ThemeColor fBg = pal.footerNeutralBg;
    ThemeColor fBd = pal.footerNeutralBorder;
    std::wstring verdict = i18n.get("fillet.status.ready");
    if (!m_state.playerTurn) {
        verdict = i18n.get("fillet.status.opponent_turn");
    } else if (cfg.filletAutoPress) {
        fBg = pal.footerWinBg;
        fBd = pal.footerWinBorder;
        verdict = i18n.get("fillet.status.auto_active");
    }

    SolidBrush fBr(toGdiColor(fBg));
    g.FillRectangle(&fBr, pad, curY, innerW, footerH);
    Pen fPen(toGdiColor(fBd), 1.0f);
    g.DrawRectangle(&fPen, pad, curY, innerW, footerH);

    RectF vRc(pad + 8.0f * scale, curY + 3.0f * scale, innerW - 16.0f * scale, 18.0f * scale);
    g.DrawString(verdict.c_str(), -1, &verdictFont, vRc, &sfCenter, &primaryBr);

    RectF tipRc(pad + 8.0f * scale, curY + 21.0f * scale, innerW - 16.0f * scale, 14.0f * scale);
    g.DrawString(i18n.get("fillet.footer_tip").c_str(), -1, &subFont, tipRc, &sfCenter, &secondaryBr);
}
