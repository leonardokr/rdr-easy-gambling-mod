#include "games/poker/poker_game.hpp"
#include "core/draw_primitives.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace {

using namespace Gdiplus;
using DrawPrimitives::drawPanelFrame;
using DrawPrimitives::drawPlayingCard;
using DrawPrimitives::hashMix;
using DrawPrimitives::toGdiColor;

/**
 * Verified script hash and static stack slot constants for
 * $/content/mini_games/poker01/poker01 in RDR1 (PC x64).
 */
constexpr uint32_t kPoker01Hash     = 0x3EA54C1Au;
constexpr size_t   kMinStackSlots   = 1381;
constexpr size_t   kReadStackSlots  = 1100;

constexpr int kSlotPlayersArrCount  = 384;
constexpr int kSlotPlayersBase      = 386;
constexpr int kPlayerStride         = 82;
constexpr int kPlayerOffHandCount7  = 18;
constexpr int kPlayerOffCards       = 20;
constexpr int kPlayerOffNumCards    = 46;
constexpr int kPlayerOffType        = 48;
constexpr int kPlayerOffChips       = 50;
constexpr int kPlayerOffCurrentBet  = 51;
constexpr int kPlayerOffTotalInPot  = 54;

constexpr int kSlotSeatsArrCount    = 878;
constexpr int kSlotSeatsBase        = 880;
constexpr int kSeatStride           = 4;

constexpr int kSlotCurrentTurnSeat  = 910;
constexpr int kSlotDeckArrCount     = 914;
constexpr int kSlotDeckBase         = 916;
constexpr int kSlotDeckNextIdx      = 1020;

constexpr int kSlotBoardArrCount    = 1022;
constexpr int kSlotBoardCards       = 1024;
constexpr int kSlotBoardNumCards    = 1050;

constexpr int kSlotBettingRound     = 1064;
constexpr int kSlotPot              = 1065;

/**
 * Structural validator verifying expected static array sizes inside poker01's stack.
 */
bool validatePokerStack(const int32_t* stk, size_t stackSize) {
    if (stackSize < kMinStackSlots) return false;
    return stk[kSlotPlayersArrCount] == 6 &&
           stk[kSlotPlayersBase + kPlayerOffHandCount7] == 7 &&
           stk[kSlotSeatsArrCount] == 6 &&
           stk[kSlotDeckArrCount] == 52 &&
           stk[kSlotBoardArrCount] == 7;
}

/**
 * In-place SEH-safe mutator shuffling only the undealt tail of poker01's deck
 * while the board still has unrevealed community cards (Pre-Flop, Flop, or Turn).
 */
bool shufflePokerDeckMutator(int32_t* stk, size_t stackSize, void* userData) {
    if (!stk || stackSize < kMinStackSlots || !userData) return false;
    int boardNum = stk[kSlotBoardNumCards];
    int deckNext = stk[kSlotDeckNextIdx];
    if (boardNum < 0 || boardNum >= 5) return false;
    if (deckNext < 0 || deckNext > 50) return false;
    uint64_t seed = *reinterpret_cast<const uint64_t*>(userData);
    return PokerEval::shuffleRemainingDeck(&stk[kSlotDeckBase], deckNext, seed);
}

/**
 * Resolves the localized Poker betting street label from i18n.
 */
std::wstring streetLabel(int bettingRound, const I18n& i18n) {
    static const char* kStreetKeys[4] = {
        "poker.street.preflop",
        "poker.street.flop",
        "poker.street.turn",
        "poker.street.river"
    };
    return i18n.get(kStreetKeys[std::clamp(bettingRound, 0, 3)]);
}

}

std::vector<const PokerPlayerInfo*> PokerGame::collectVisibleOpponents(const ModConfig& cfg) const {
    std::vector<const PokerPlayerInfo*> visible;
    for (const auto& o : m_state.opponents) {
        if (!cfg.showFoldedPlayers && o.hasFolded) continue;
        visible.push_back(&o);
    }
    return visible;
}

bool PokerGame::onTertiaryHotkey(ModConfig& cfg, const RdrEngine& engine) {
    (void)cfg;
    if (!m_state.inPokerGame || m_state.boardCount >= 5) return false;

    static uint64_t s_shuffleCounter = 0;
    LARGE_INTEGER qpc{};
    QueryPerformanceCounter(&qpc);
    uint64_t seed = static_cast<uint64_t>(qpc.QuadPart) ^
                    (GetTickCount64() << 17) ^
                    (++s_shuffleCounter * 0x9E3779B97F4A7C15ULL);

    if (!engine.mutateScriptStack(kPoker01Hash, kMinStackSlots, validatePokerStack, shufflePokerDeckMutator, &seed)) {
        return false;
    }
    poll(engine);
    return true;
}

bool PokerGame::poll(const RdrEngine& engine) {
    PokerTableState st;
    if (!engine.isInitialized()) {
        m_state = st;
        return false;
    }

    std::array<int32_t, kReadStackSlots> v{};
    if (!engine.copyScriptStack(kPoker01Hash, kMinStackSlots, validatePokerStack, v.data(), v.size())) {
        m_state = st;
        return false;
    }

    st.inPokerGame = true;
    st.bettingRound = std::clamp(v[kSlotBettingRound], 0, 3);
    st.pot = std::max(0, v[kSlotPot]);
    st.currentTurnSeat = v[kSlotCurrentTurnSeat];

    int rawBoardCount = std::clamp(v[kSlotBoardNumCards], 0, 5);
    st.boardCount = 0;
    for (int i = 0; i < rawBoardCount; ++i) {
        PokerCard c{ v[kSlotBoardCards + 2 * i], v[kSlotBoardCards + 2 * i + 1] };
        if (c.isValid()) {
            st.boardCards[st.boardCount++] = c;
        }
    }

    int deckIdx = v[kSlotDeckNextIdx];
    int remainingToDeal = 5 - st.boardCount;
    if (remainingToDeal > 0 && deckIdx >= 0 && deckIdx < 52) {
        st.nextBoardCount = 0;
        for (int i = 0; i < remainingToDeal && (deckIdx + i) < 52; ++i) {
            int pos = deckIdx + i;
            PokerCard c{ v[kSlotDeckBase + 2 * pos], v[kSlotDeckBase + 2 * pos + 1] };
            if (c.isValid()) {
                st.nextBoardCards[st.nextBoardCount++] = c;
            }
        }
    }

    std::vector<PokerPlayerInfo> seated;
    int humanSeat = -1;

    for (int s = 0; s < 6; ++s) {
        int isOcc = v[kSlotSeatsBase + s * kSeatStride];
        int pidx  = v[kSlotSeatsBase + s * kSeatStride + 1];
        if (!isOcc || pidx < 0 || pidx >= 6) continue;

        int b = kSlotPlayersBase + pidx * kPlayerStride;
        int pType = v[b + kPlayerOffType];
        if (pType == 3) continue;

        PokerPlayerInfo pi;
        pi.playerIndex = pidx;
        pi.seatId = s;
        pi.isHuman = (pType == 1);
        pi.isCurrentTurn = (s == st.currentTurnSeat);
        pi.chips = std::max(0, v[b + kPlayerOffChips]);
        pi.currentBet = std::max(0, v[b + kPlayerOffCurrentBet]);
        pi.totalInPot = std::max(0, v[b + kPlayerOffTotalInPot]);

        if (!pi.isHuman) {
            uint32_t actorHandle = static_cast<uint32_t>(v[b]);
            pi.displayName = engine.resolveActorDisplayName(actorHandle);
        }

        int nc = std::clamp(v[b + kPlayerOffNumCards], 0, 2);
        pi.numCards = 0;
        for (int c = 0; c < nc; ++c) {
            PokerCard card{ v[b + kPlayerOffCards + 2 * c], v[b + kPlayerOffCards + 2 * c + 1] };
            if (card.isValid()) {
                pi.holeCards[pi.numCards++] = card;
            }
        }

        pi.hasFolded = (pi.numCards < 2);

        if (pi.numCards == 2) {
            PokerCard cur7[7];
            int curTotal = 0;
            cur7[curTotal++] = pi.holeCards[0];
            cur7[curTotal++] = pi.holeCards[1];
            for (int c = 0; c < st.boardCount; ++c) {
                cur7[curTotal++] = st.boardCards[c];
            }
            pi.eval = PokerEval::evaluate(cur7, curTotal);

            PokerCard final7[7];
            int finalTotal = 0;
            final7[finalTotal++] = pi.holeCards[0];
            final7[finalTotal++] = pi.holeCards[1];
            for (int c = 0; c < st.boardCount; ++c) {
                final7[finalTotal++] = st.boardCards[c];
            }
            for (int c = 0; c < st.nextBoardCount && finalTotal < 7; ++c) {
                final7[finalTotal++] = st.nextBoardCards[c];
            }
            pi.projectedEval = PokerEval::evaluate(final7, finalTotal);
        }

        if (pi.isHuman) {
            humanSeat = s;
        }
        seated.push_back(pi);
    }

    if (seated.empty() || humanSeat < 0) {
        st.inPokerGame = false;
        m_state = st;
        return false;
    }

    bool anyCardsDealt = false;
    for (const auto& p : seated) {
        if (p.numCards == 2) {
            anyCardsDealt = true;
            break;
        }
    }

    for (auto& p : seated) {
        p.relSeat = (p.seatId - humanSeat + 6) % 6;
        if (!anyCardsDealt) {
            p.hasFolded = false;
        }
        if (p.isHuman) {
            st.hasHuman = true;
            st.human = p;
        } else {
            st.opponents.push_back(p);
        }
    }

    std::sort(st.opponents.begin(), st.opponents.end(),
        [](const PokerPlayerInfo& a, const PokerPlayerInfo& b) {
            return a.relSeat < b.relSeat;
        });

    if (st.hasHuman && st.human.numCards == 2 && st.human.eval.score > 0) {
        for (auto& opp : st.opponents) {
            if (opp.numCards == 2 && opp.eval.score > 0) {
                if (st.human.eval.score > opp.eval.score) opp.vsHuman = +1;
                else if (st.human.eval.score < opp.eval.score) opp.vsHuman = -1;
                else opp.vsHuman = 0;
            }
            if (opp.numCards == 2 && st.human.projectedEval.score > 0 && opp.projectedEval.score > 0) {
                if (st.human.projectedEval.score > opp.projectedEval.score) opp.projectedVsHuman = +1;
                else if (st.human.projectedEval.score < opp.projectedEval.score) opp.projectedVsHuman = -1;
                else opp.projectedVsHuman = 0;
            }
        }
    }

    m_state = std::move(st);
    return m_state.inPokerGame;
}

uint64_t PokerGame::stateHash(const ModConfig& cfg) const {
    uint64_t h = 0x9E3779B97F4A7C15ULL;
    hashMix(h, cfg.showNextBoardCards ? 1 : 0);
    hashMix(h, cfg.showHandStrength ? 1 : 0);
    hashMix(h, cfg.showFoldedPlayers ? 1 : 0);
    hashMix(h, cfg.showPotAndBoard ? 1 : 0);
    hashMix(h, static_cast<uint64_t>(m_state.pot));
    hashMix(h, static_cast<uint64_t>(m_state.bettingRound));
    hashMix(h, static_cast<uint64_t>(m_state.currentTurnSeat + 10));
    hashMix(h, static_cast<uint64_t>(m_state.boardCount));
    for (int i = 0; i < m_state.boardCount; ++i) {
        hashMix(h, static_cast<uint64_t>((m_state.boardCards[i].rank + 1) * 8 + m_state.boardCards[i].suit));
    }
    if (cfg.showNextBoardCards) {
        hashMix(h, static_cast<uint64_t>(m_state.nextBoardCount));
        for (int i = 0; i < m_state.nextBoardCount; ++i) {
            hashMix(h, static_cast<uint64_t>((m_state.nextBoardCards[i].rank + 1) * 8 + m_state.nextBoardCards[i].suit));
        }
    }
    hashMix(h, m_state.hasHuman ? 1 : 0);
    if (m_state.hasHuman) {
        hashMix(h, static_cast<uint64_t>(m_state.human.chips));
        hashMix(h, m_state.human.hasFolded ? 1 : 0);
        hashMix(h, static_cast<uint64_t>(m_state.human.numCards));
        hashMix(h, m_state.human.eval.score);
        hashMix(h, m_state.human.projectedEval.score);
        for (int c = 0; c < m_state.human.numCards; ++c) {
            hashMix(h, static_cast<uint64_t>((m_state.human.holeCards[c].rank + 1) * 8 + m_state.human.holeCards[c].suit));
        }
    }
    hashMix(h, m_state.opponents.size());
    for (const auto& o : m_state.opponents) {
        hashMix(h, static_cast<uint64_t>(o.seatId));
        hashMix(h, static_cast<uint64_t>(o.chips));
        hashMix(h, o.isCurrentTurn ? 1 : 0);
        hashMix(h, o.hasFolded ? 1 : 0);
        hashMix(h, static_cast<uint64_t>(o.numCards));
        hashMix(h, o.eval.score);
        hashMix(h, o.projectedEval.score);
        hashMix(h, static_cast<uint64_t>(o.vsHuman + 2));
        hashMix(h, static_cast<uint64_t>(o.projectedVsHuman + 2));
        for (wchar_t ch : o.displayName) {
            hashMix(h, static_cast<uint64_t>(ch));
        }
        for (int c = 0; c < o.numCards; ++c) {
            hashMix(h, static_cast<uint64_t>((o.holeCards[c].rank + 1) * 8 + o.holeCards[c].suit));
        }
    }
    return h;
}

void PokerGame::measurePanel(float s, const ModConfig& cfg, float& outW, float& outH) const {
    auto visibleOpps = collectVisibleOpponents(cfg);
    const float pad = 12.0f * s;
    const float headerH = 34.0f * s;
    const float boardH = cfg.showPotAndBoard ? (68.0f * s) : 0.0f;
    const float rowH = 56.0f * s;
    const float rowGap = 6.0f * s;
    const float footerH = 44.0f * s;

    int oppRows = std::max(1, static_cast<int>(visibleOpps.size()));
    outW = 436.0f * s;
    outH = headerH + pad * 0.7f
         + (boardH > 0.0f ? (boardH + pad * 0.6f) : 0.0f)
         + oppRows * rowH + (oppRows - 1) * rowGap
         + pad * 0.7f + footerH + pad * 0.6f;
}

void PokerGame::render(
    Graphics& g,
    float panelW,
    float panelH,
    float s,
    const ModConfig& cfg,
    const I18n& i18n,
    const Theme& theme) const
{
    const ThemePalette& pal = theme.palette();
    const bool useProjected = cfg.showNextBoardCards && m_state.boardCount < 5 && m_state.nextBoardCount > 0;
    auto visibleOpps = collectVisibleOpponents(cfg);

    const float pad = 12.0f * s;
    const float headerH = 34.0f * s;
    const float boardH = cfg.showPotAndBoard ? (68.0f * s) : 0.0f;
    const float rowH = 56.0f * s;
    const float rowGap = 6.0f * s;
    const float footerH = 44.0f * s;

    std::wstring titleTxt = i18n.get("poker.title");
    const bool canShuffle = (m_state.boardCount < 5);
    std::wstring hotkeysStr = canShuffle
        ? i18n.get(cfg.showNextBoardCards ? "poker.hotkey_bar_on" : "poker.hotkey_bar_off")
        : i18n.get(cfg.showNextBoardCards ? "common.hotkey_hide_peek_on" : "common.hotkey_hide_peek_off");
    drawPanelFrame(g, panelW, panelH, headerH, pad, s, pal, titleTxt, hotkeysStr);

    FontFamily uiFam(L"Segoe UI");
    Font subFont(&uiFam, 10.5f * s, FontStyleRegular, UnitPixel);
    Font nameFont(&uiFam, 12.5f * s, FontStyleBold, UnitPixel);
    Font smallBold(&uiFam, 10.5f * s, FontStyleBold, UnitPixel);

    SolidBrush primaryBr(toGdiColor(pal.textPrimary));
    SolidBrush secondaryBr(toGdiColor(pal.textSecondary));
    SolidBrush mutedBr(toGdiColor(pal.textMuted));
    SolidBrush accentBr(toGdiColor(pal.textAccent));

    StringFormat sfLeft;
    sfLeft.SetAlignment(StringAlignmentNear);
    sfLeft.SetLineAlignment(StringAlignmentCenter);
    sfLeft.SetTrimming(StringTrimmingEllipsisCharacter);
    sfLeft.SetFormatFlags(StringFormatFlagsNoWrap);

    StringFormat sfRight;
    sfRight.SetAlignment(StringAlignmentFar);
    sfRight.SetLineAlignment(StringAlignmentCenter);
    sfRight.SetFormatFlags(StringFormatFlagsNoWrap);

    StringFormat sfCenter;
    sfCenter.SetAlignment(StringAlignmentCenter);
    sfCenter.SetLineAlignment(StringAlignmentCenter);

    float curY = headerH + pad * 0.7f;

    if (boardH > 0.0f) {
        SolidBrush boardBoxBr(toGdiColor(pal.boardBg));
        g.FillRectangle(&boardBoxBr, pad, curY, panelW - pad * 2.0f, boardH);
        Pen boardPen(toGdiColor(pal.boardBorder), 1.0f * s);
        g.DrawRectangle(&boardPen, pad, curY, panelW - pad * 2.0f, boardH);

        std::wstring streetStr = streetLabel(m_state.bettingRound, i18n);
        RectF potTitleRc(pad + 8.0f * s, curY + 8.0f * s, 134.0f * s, 20.0f * s);
        g.DrawString(streetStr.c_str(), -1, &subFont, potTitleRc, &sfLeft, &secondaryBr);

        std::wstring potVal = i18n.get("poker.pot_prefix") + std::to_wstring(m_state.pot) + i18n.get("common.chips_suffix");
        RectF potValRc(pad + 8.0f * s, curY + 30.0f * s, 148.0f * s, 24.0f * s);
        g.DrawString(potVal.c_str(), -1, &nameFont, potValRc, &sfLeft, &accentBr);

        float cw = 36.0f * s;
        float ch = 50.0f * s;
        float cgap = 5.0f * s;
        float totalCardsW = 5 * cw + 4 * cgap;
        float bx = panelW - pad - 8.0f * s - totalCardsW;
        float by = curY + (boardH - ch) * 0.5f;

        for (int i = 0; i < 5; ++i) {
            float cx = bx + i * (cw + cgap);
            if (i < m_state.boardCount) {
                drawPlayingCard(g, m_state.boardCards[i], pal, cx, by, cw, ch, s, false);
            } else if (cfg.showNextBoardCards && (i - m_state.boardCount) < m_state.nextBoardCount) {
                drawPlayingCard(g, m_state.nextBoardCards[i - m_state.boardCount], pal, cx, by, cw, ch, s, true);
            } else {
                SolidBrush emptyBr(toGdiColor(pal.cardEmptyBg));
                g.FillRectangle(&emptyBr, cx, by, cw, ch);
                Pen emptyPen(toGdiColor(pal.cardEmptyBorder), 1.0f * s);
                g.DrawRectangle(&emptyPen, cx, by, cw, ch);
            }
        }

        curY += boardH + pad * 0.6f;
    }

    if (visibleOpps.empty()) {
        SolidBrush rowBr(toGdiColor(pal.rowBg));
        g.FillRectangle(&rowBr, pad, curY, panelW - pad * 2.0f, rowH);
        std::wstring waitTxt = i18n.get("poker.status.waiting_deal");
        RectF msgRc(pad, curY, panelW - pad * 2.0f, rowH);
        g.DrawString(waitTxt.c_str(), -1, &subFont, msgRc, &sfCenter, &secondaryBr);
        curY += rowH;
    } else {
        float cw = 34.0f * s;
        float ch = 46.0f * s;
        float cgap = 5.0f * s;

        for (size_t idx = 0; idx < visibleOpps.size(); ++idx) {
            const PokerPlayerInfo& o = *visibleOpps[idx];
            float rx = pad;
            float rw = panelW - pad * 2.0f;

            Color rowBg = o.hasFolded
                ? toGdiColor(pal.rowFoldedBg)
                : toGdiColor(o.isCurrentTurn ? pal.rowTurnBg : pal.rowBg);
            SolidBrush rowBr(rowBg);
            g.FillRectangle(&rowBr, rx, curY, rw, rowH);

            if (o.isCurrentTurn && !o.hasFolded) {
                Pen turnPen(toGdiColor(pal.rowTurnBorder), std::max(1.2f, 1.5f * s));
                g.DrawRectangle(&turnPen, rx, curY, rw, rowH);
            } else {
                Pen rowPen(toGdiColor(pal.rowBorder), 1.0f * s);
                g.DrawRectangle(&rowPen, rx, curY, rw, rowH);
            }

            std::wstring oppName = !o.displayName.empty()
                ? o.displayName
                : (i18n.get("common.seat_generic") + std::to_wstring(o.seatId + 1));
            if (o.isCurrentTurn && !o.hasFolded) {
                oppName += L"  \u25C0";
            }
            std::wstring chipsStr = std::to_wstring(o.chips) + i18n.get("common.chips_suffix");

            float cardX0 = rx + rw - (cw * 2.0f + cgap) - 9.0f * s;
            float pillW = 108.0f * s;
            float nameMaxW = (o.hasFolded ? (rx + rw - 92.0f * s) : (cardX0 - pillW - 14.0f * s)) - (rx + 9.0f * s);

            RectF nameRc(rx + 9.0f * s, curY + 5.0f * s, std::max(80.0f * s, nameMaxW), 21.0f * s);
            g.DrawString(oppName.c_str(), -1, &nameFont, nameRc, &sfLeft, o.hasFolded ? &mutedBr : &primaryBr);

            RectF chipRc(rx + 9.0f * s, curY + 29.0f * s, 108.0f * s, 19.0f * s);
            g.DrawString(chipsStr.c_str(), -1, &subFont, chipRc, &sfLeft, o.hasFolded ? &mutedBr : &accentBr);

            if (o.hasFolded) {
                float bw = 72.0f * s;
                float bh = 22.0f * s;
                float bx = rx + rw - bw - 10.0f * s;
                float by = curY + (rowH - bh) * 0.5f;
                SolidBrush foldBg(toGdiColor(pal.badgeFoldedBg));
                g.FillRectangle(&foldBg, bx, by, bw, bh);
                std::wstring foldedTxt = i18n.get("poker.status.folded");
                RectF fRc(bx, by, bw, bh);
                g.DrawString(foldedTxt.c_str(), -1, &smallBold, fRc, &sfCenter, &secondaryBr);
            } else if (o.numCards == 2) {
                float cardY = curY + (rowH - ch) * 0.5f;
                drawPlayingCard(g, o.holeCards[0], pal, cardX0, cardY, cw, ch, s, false);
                drawPlayingCard(g, o.holeCards[1], pal, cardX0 + cw + cgap, cardY, cw, ch, s, false);

                const HandEval& activeEval = useProjected ? o.projectedEval : o.eval;
                const int activeVs = useProjected ? o.projectedVsHuman : o.vsHuman;

                if (cfg.showHandStrength && activeEval.category != HandCategory::None) {
                    std::wstring evalTxt = useProjected
                        ? (i18n.get("poker.projected_prefix") + i18n.get(activeEval.translationKey()))
                        : i18n.get(activeEval.translationKey());
                    float midX = rx + 114.0f * s;
                    float midW = cardX0 - midX - 8.0f * s;
                    RectF evalRc(midX, curY + 28.0f * s, std::max(40.0f * s, midW), 20.0f * s);
                    g.DrawString(evalTxt.c_str(), -1, &subFont, evalRc, &sfRight, &secondaryBr);

                    const HandEval& humanEval = useProjected ? m_state.human.projectedEval : m_state.human.eval;
                    if (m_state.hasHuman && m_state.human.numCards == 2 && humanEval.score > 0) {
                        Color pillBg, pillFg;
                        std::wstring pillTxt;
                        if (activeVs > 0) {
                            pillBg = toGdiColor(pal.badgeWinBg);
                            pillFg = toGdiColor(pal.badgeWinText);
                            pillTxt = i18n.get("poker.badge.you_beat");
                        } else if (activeVs < 0) {
                            pillBg = toGdiColor(pal.badgeLoseBg);
                            pillFg = toGdiColor(pal.badgeLoseText);
                            pillTxt = i18n.get("poker.badge.beats_you");
                        } else {
                            pillBg = toGdiColor(pal.badgeTieBg);
                            pillFg = toGdiColor(pal.badgeTieText);
                            pillTxt = i18n.get("poker.badge.tie");
                        }
                        float ph = 18.0f * s;
                        float px = cardX0 - pillW - 8.0f * s;
                        float py = curY + 7.0f * s;
                        SolidBrush pBr(pillBg);
                        g.FillRectangle(&pBr, px, py, pillW, ph);
                        SolidBrush ptBr(pillFg);
                        RectF pRc(px, py, pillW, ph);
                        g.DrawString(pillTxt.c_str(), -1, &smallBold, pRc, &sfCenter, &ptBr);
                    }
                }
            } else {
                std::wstring noCardsTxt = i18n.get("poker.status.no_cards");
                RectF waitRc(rx + 120.0f * s, curY, rw - 130.0f * s, rowH);
                g.DrawString(noCardsTxt.c_str(), -1, &subFont, waitRc, &sfRight, &secondaryBr);
            }

            curY += rowH + (idx + 1 < visibleOpps.size() ? rowGap : 0.0f);
        }
    }

    curY += pad * 0.7f;

    if (cfg.showHandStrength && m_state.hasHuman && m_state.human.numCards == 2) {
        int worstVs = +1;
        int activeOpps = 0;
        for (const auto& o : m_state.opponents) {
            const HandEval& oppEval = useProjected ? o.projectedEval : o.eval;
            const int oppVs = useProjected ? o.projectedVsHuman : o.vsHuman;
            if (!o.hasFolded && o.numCards == 2 && oppEval.score > 0) {
                activeOpps++;
                if (oppVs < worstVs) worstVs = oppVs;
            }
        }

        Color footBg = (activeOpps == 0)
            ? toGdiColor(pal.footerNeutralBg)
            : (worstVs > 0 ? toGdiColor(pal.footerWinBg)
               : (worstVs == 0 ? toGdiColor(pal.footerTieBg) : toGdiColor(pal.footerLoseBg)));
        Color footBorder = (activeOpps == 0)
            ? toGdiColor(pal.footerNeutralBorder)
            : (worstVs > 0 ? toGdiColor(pal.footerWinBorder)
               : (worstVs == 0 ? toGdiColor(pal.footerTieBorder) : toGdiColor(pal.footerLoseBorder)));

        SolidBrush fBr(footBg);
        g.FillRectangle(&fBr, pad, curY, panelW - pad * 2.0f, footerH);
        Pen fPen(footBorder, 1.2f * s);
        g.DrawRectangle(&fPen, pad, curY, panelW - pad * 2.0f, footerH);

        const HandEval& humanEval = useProjected ? m_state.human.projectedEval : m_state.human.eval;
        std::wstring myHand = i18n.get(useProjected ? "poker.summary.your_hand_final" : "poker.summary.your_hand")
                            + i18n.get(humanEval.translationKey());
        RectF lhRc(pad + 10.0f * s, curY + 3.0f * s, panelW - pad * 2.0f - 20.0f * s, 19.0f * s);
        g.DrawString(myHand.c_str(), -1, &nameFont, lhRc, &sfLeft, &primaryBr);

        std::wstring verdict;
        if (activeOpps == 0) {
            verdict = i18n.get("poker.verdict.all_folded");
        } else if (worstVs > 0) {
            verdict = i18n.get(useProjected ? "poker.verdict.best_hand_final" : "poker.verdict.best_hand");
        } else if (worstVs == 0) {
            verdict = i18n.get(useProjected ? "poker.verdict.tied_lead_final" : "poker.verdict.tied_lead");
        } else {
            verdict = i18n.get(useProjected ? "poker.verdict.opponent_ahead_final" : "poker.verdict.opponent_ahead");
        }
        RectF lvRc(pad + 10.0f * s, curY + 22.0f * s, panelW - pad * 2.0f - 20.0f * s, 19.0f * s);
        g.DrawString(verdict.c_str(), -1, &smallBold, lvRc, &sfLeft, &accentBr);
    } else {
        SolidBrush fBr(toGdiColor(pal.footerNeutralBg));
        g.FillRectangle(&fBr, pad, curY, panelW - pad * 2.0f, footerH);
        Pen fPen(toGdiColor(pal.footerNeutralBorder), 1.2f * s);
        g.DrawRectangle(&fPen, pad, curY, panelW - pad * 2.0f, footerH);

        std::wstring statusLine = (m_state.hasHuman && m_state.human.hasFolded)
            ? (i18n.get("poker.summary.your_hand") + i18n.get("poker.status.folded"))
            : i18n.get("poker.status.waiting_deal");
        RectF lhRc(pad + 10.0f * s, curY + 3.0f * s, panelW - pad * 2.0f - 20.0f * s, 19.0f * s);
        g.DrawString(statusLine.c_str(), -1, &nameFont, lhRc, &sfLeft, &secondaryBr);

        std::wstring tipTxt = i18n.get("poker.footer_tip");
        RectF lvRc(pad + 10.0f * s, curY + 22.0f * s, panelW - pad * 2.0f - 20.0f * s, 19.0f * s);
        g.DrawString(tipTxt.c_str(), -1, &subFont, lvRc, &sfLeft, &mutedBr);
    }
}
