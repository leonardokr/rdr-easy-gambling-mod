#include "games/liars_dice/liars_dice_game.hpp"
#include "core/draw_primitives.hpp"

#include <algorithm>
#include <array>
#include <string>

namespace {

using namespace Gdiplus;
using DrawPrimitives::drawDieFace;
using DrawPrimitives::drawPanelFrame;
using DrawPrimitives::hashMix;
using DrawPrimitives::toGdiColor;

/**
 * Verified script hash and static stack slot constants for
 * $/content/mini_games/liarsdice/liarsdice in RDR1 (PC x64).
 */
constexpr uint32_t kLiarsDiceHash       = 0x681AA792u;
constexpr size_t   kMinStackSlots       = 1050;
constexpr size_t   kReadStackSlots      = 1046;

constexpr int kSlotPlayersArrCount      = 131;
constexpr int kSlotPlayersBase          = 133;
constexpr int kPlayerStride             = 90;
constexpr int kPlayerOffDieObjArrCount  = 18;
constexpr int kPlayerOffIsHuman         = 30;

constexpr int kSlotSeatsArrCount        = 673;
constexpr int kSlotSeatsBase            = 675;
constexpr int kSeatStride               = 4;

constexpr int kSlotCurrentTurnSeat      = 700;
constexpr int kSlotBidQuantity          = 703;
constexpr int kSlotBidFace              = 704;
constexpr int kSlotLastBidderPlayer     = 705;

constexpr int kSlotCupsArrCount         = 753;
constexpr int kSlotCupsBase             = 755;
constexpr int kCupStride                = 18;
constexpr int kCupOffDiceStart          = 2;
constexpr int kCupOffNumDice            = 12;

/**
 * Structural validator verifying expected static array sizes inside liarsdice's stack.
 */
bool validateLiarsDiceStack(const int32_t* stk, size_t stackSize) {
    if (stackSize < kMinStackSlots) return false;
    return stk[kSlotPlayersArrCount] == 6 &&
           stk[kSlotPlayersBase + kPlayerOffDieObjArrCount] == 5 &&
           stk[kSlotSeatsArrCount] == 6 &&
           stk[kSlotCupsArrCount] == 16 &&
           stk[kSlotCupsBase] == 5;
}

}

bool LiarsDiceGame::poll(const RdrEngine& engine) {
    LiarsDiceTableState st;
    if (!engine.isInitialized()) {
        m_state = st;
        return false;
    }

    std::array<int32_t, kReadStackSlots> v{};
    if (!engine.copyScriptStack(kLiarsDiceHash, kMinStackSlots, validateLiarsDiceStack, v.data(), v.size())) {
        m_state = st;
        return false;
    }

    st.currentTurnSeat = v[kSlotCurrentTurnSeat];
    st.bidQuantity = std::max(0, v[kSlotBidQuantity]);
    st.bidFace = v[kSlotBidFace];
    st.lastBidderPlayerIndex = v[kSlotLastBidderPlayer];
    if (st.lastBidderPlayerIndex < 0 || st.bidQuantity <= 0 || st.bidFace < 1 || st.bidFace > 6) {
        st.bidQuantity = 0;
        st.bidFace = 0;
        st.lastBidderPlayerIndex = -1;
    }

    std::vector<LiarsDicePlayerInfo> seated;
    std::vector<int> allTableDice;
    int humanSeat = -1;

    for (int s = 0; s < 6; ++s) {
        int isOcc = v[kSlotSeatsBase + s * kSeatStride];
        int pidx  = v[kSlotSeatsBase + s * kSeatStride + 1];
        if (!isOcc || pidx < 0 || pidx >= 6) continue;

        int pb = kSlotPlayersBase + pidx * kPlayerStride;
        int cb = kSlotCupsBase + s * kCupStride;

        LiarsDicePlayerInfo pi;
        pi.playerIndex = pidx;
        pi.seatId = s;
        pi.isHuman = (v[pb + kPlayerOffIsHuman] != 0);
        pi.isCurrentTurn = (s == st.currentTurnSeat);

        if (!pi.isHuman) {
            uint32_t actorHandle = static_cast<uint32_t>(v[pb]);
            pi.displayName = engine.resolveActorDisplayName(actorHandle);
        }

        int nd = std::clamp(v[cb + kCupOffNumDice], 0, 5);
        pi.numDice = 0;
        for (int d = 0; d < nd; ++d) {
            int face = v[cb + kCupOffDiceStart + 2 * d];
            if (face >= 1 && face <= 6) {
                pi.dice[pi.numDice++] = face;
                allTableDice.push_back(face);
            }
        }

        if (pi.isHuman) {
            humanSeat = s;
        }
        seated.push_back(pi);
    }

    if (seated.empty() || humanSeat < 0) {
        m_state = LiarsDiceTableState{};
        return false;
    }

    st.inLiarsDiceGame = true;
    for (auto& p : seated) {
        p.relSeat = (p.seatId - humanSeat + 6) % 6;
        if (p.isHuman) {
            st.hasHuman = true;
            st.human = p;
        } else {
            st.opponents.push_back(p);
        }
    }

    std::sort(st.opponents.begin(), st.opponents.end(),
        [](const LiarsDicePlayerInfo& a, const LiarsDicePlayerInfo& b) {
            return a.relSeat < b.relSeat;
        });

    st.summary = LiarsDiceEval::evaluate(
        allTableDice.data(),
        static_cast<int>(allTableDice.size()),
        st.bidQuantity,
        st.bidFace);

    m_state = std::move(st);
    return true;
}

uint64_t LiarsDiceGame::stateHash(const ModConfig& cfg) const {
    uint64_t h = 0x2545F4914F6CDD1DULL;
    hashMix(h, cfg.showHandStrength ? 1 : 0);
    hashMix(h, static_cast<uint64_t>(m_state.currentTurnSeat + 10));
    hashMix(h, static_cast<uint64_t>(m_state.bidQuantity));
    hashMix(h, static_cast<uint64_t>(m_state.bidFace));
    hashMix(h, static_cast<uint64_t>(m_state.lastBidderPlayerIndex + 10));
    hashMix(h, static_cast<uint64_t>(m_state.summary.totalDice));

    if (m_state.hasHuman) {
        hashMix(h, static_cast<uint64_t>(m_state.human.numDice));
        for (int d = 0; d < m_state.human.numDice; ++d) {
            hashMix(h, static_cast<uint64_t>(m_state.human.dice[d]));
        }
    }

    hashMix(h, m_state.opponents.size());
    for (const auto& o : m_state.opponents) {
        hashMix(h, static_cast<uint64_t>(o.seatId));
        hashMix(h, o.isCurrentTurn ? 1 : 0);
        hashMix(h, static_cast<uint64_t>(o.numDice));
        for (wchar_t ch : o.displayName) {
            hashMix(h, static_cast<uint64_t>(ch));
        }
        for (int d = 0; d < o.numDice; ++d) {
            hashMix(h, static_cast<uint64_t>(o.dice[d]));
        }
    }
    return h;
}

void LiarsDiceGame::measurePanel(float s, const ModConfig&, float& outW, float& outH) const {
    const float pad = 12.0f * s;
    const float headerH = 34.0f * s;
    const float countsH = 74.0f * s;
    const float rowH = 54.0f * s;
    const float rowGap = 6.0f * s;
    const float footerH = 44.0f * s;

    int oppRows = std::max(1, static_cast<int>(m_state.opponents.size()));
    outW = 436.0f * s;
    outH = headerH + pad * 0.7f
         + countsH + pad * 0.6f
         + oppRows * rowH + (oppRows - 1) * rowGap
         + pad * 0.7f + footerH + pad * 0.6f;
}

void LiarsDiceGame::render(
    Graphics& g,
    float panelW,
    float panelH,
    float s,
    const ModConfig& cfg,
    const I18n& i18n,
    const Theme& theme) const
{
    const ThemePalette& pal = theme.palette();
    const float pad = 12.0f * s;
    const float headerH = 34.0f * s;
    const float countsH = 74.0f * s;
    const float rowH = 54.0f * s;
    const float rowGap = 6.0f * s;
    const float footerH = 44.0f * s;
    const float boxW = panelW - pad * 2.0f;

    std::wstring titleTxt = i18n.get("liars_dice.title");
    std::wstring hotkeysStr = i18n.get("common.hotkey_hide_only");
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

    SolidBrush countsBgBr(toGdiColor(pal.boardBg));
    g.FillRectangle(&countsBgBr, pad, curY, boxW, countsH);
    Pen countsPen(toGdiColor(pal.boardBorder), 1.0f * s);
    g.DrawRectangle(&countsPen, pad, curY, boxW, countsH);

    std::wstring tableHdr = i18n.get("liars_dice.table_counts")
                          + L" (" + std::to_wstring(m_state.summary.totalDice)
                          + i18n.get("liars_dice.dice_suffix") + L")";
    RectF thRc(pad + 9.0f * s, curY + 4.0f * s, boxW * 0.55f, 19.0f * s);
    g.DrawString(tableHdr.c_str(), -1, &subFont, thRc, &sfLeft, &secondaryBr);

    std::wstring bidHdr;
    if (m_state.bidQuantity > 0 && m_state.bidFace >= 1 && m_state.bidFace <= 6) {
        bidHdr = i18n.get("liars_dice.bid_prefix")
               + std::to_wstring(m_state.bidQuantity) + L"x ["
               + std::to_wstring(m_state.bidFace) + L"]";
    } else {
        bidHdr = i18n.get("liars_dice.no_bid");
    }
    RectF bhRc(pad + boxW * 0.45f, curY + 4.0f * s, boxW * 0.55f - 9.0f * s, 19.0f * s);
    g.DrawString(bidHdr.c_str(), -1, &smallBold, bhRc, &sfRight, &accentBr);

    float cellW = (boxW - 18.0f * s) / 6.0f;
    float dieSz = 26.0f * s;
    float dieY = curY + 26.0f * s;
    for (int f = 1; f <= 6; ++f) {
        float cx0 = pad + 9.0f * s + static_cast<float>(f - 1) * cellW;
        float dx = cx0 + (cellW - dieSz) * 0.5f;
        bool isBidFace = (m_state.bidQuantity > 0 && m_state.bidFace == f);
        drawDieFace(g, f, pal, dx, dieY, dieSz, s, isBidFace);

        int cnt = m_state.summary.faceCounts[static_cast<size_t>(f)];
        std::wstring cntStr = std::to_wstring(cnt) + L"x";
        RectF cRc(cx0, dieY + dieSz + 2.0f * s, cellW, 18.0f * s);
        SolidBrush* cntBr = isBidFace ? &accentBr : (cnt > 0 ? &primaryBr : &mutedBr);
        g.DrawString(cntStr.c_str(), -1, &smallBold, cRc, &sfCenter, cntBr);
    }

    curY += countsH + pad * 0.6f;

    if (m_state.opponents.empty()) {
        SolidBrush rowBr(toGdiColor(pal.rowBg));
        g.FillRectangle(&rowBr, pad, curY, boxW, rowH);
        std::wstring waitTxt = i18n.get("liars_dice.waiting");
        RectF msgRc(pad, curY, boxW, rowH);
        g.DrawString(waitTxt.c_str(), -1, &subFont, msgRc, &sfCenter, &secondaryBr);
        curY += rowH;
    } else {
        float oppDieSz = 30.0f * s;
        float oppDieGap = 5.0f * s;
        float diceRightEdge = pad + boxW - 9.0f * s;

        for (size_t idx = 0; idx < m_state.opponents.size(); ++idx) {
            const LiarsDicePlayerInfo& o = m_state.opponents[idx];
            bool isOut = (o.numDice == 0);

            Color rowBg = isOut
                ? toGdiColor(pal.rowFoldedBg)
                : toGdiColor(o.isCurrentTurn ? pal.rowTurnBg : pal.rowBg);
            SolidBrush rowBr(rowBg);
            g.FillRectangle(&rowBr, pad, curY, boxW, rowH);

            if (o.isCurrentTurn && !isOut) {
                Pen turnPen(toGdiColor(pal.rowTurnBorder), std::max(1.2f, 1.5f * s));
                g.DrawRectangle(&turnPen, pad, curY, boxW, rowH);
            } else {
                Pen rowPen(toGdiColor(pal.rowBorder), 1.0f * s);
                g.DrawRectangle(&rowPen, pad, curY, boxW, rowH);
            }

            std::wstring oppName = !o.displayName.empty()
                ? o.displayName
                : (i18n.get("common.seat_generic") + std::to_wstring(o.seatId + 1));
            if (o.isCurrentTurn && !isOut) {
                oppName += L"  \u25C0";
            }

            float maxDiceW = 5 * oppDieSz + 4 * oppDieGap;
            float nameMaxW = (diceRightEdge - maxDiceW - 12.0f * s) - (pad + 9.0f * s);
            RectF nameRc(pad + 9.0f * s, curY + 6.0f * s, std::max(90.0f * s, nameMaxW), 21.0f * s);
            g.DrawString(oppName.c_str(), -1, &nameFont, nameRc, &sfLeft, isOut ? &mutedBr : &primaryBr);

            std::wstring diceMeta = isOut
                ? i18n.get("liars_dice.eliminated")
                : (std::to_wstring(o.numDice) + i18n.get("liars_dice.dice_suffix"));
            RectF dmRc(pad + 9.0f * s, curY + 29.0f * s, 140.0f * s, 19.0f * s);
            g.DrawString(diceMeta.c_str(), -1, &subFont, dmRc, &sfLeft, isOut ? &mutedBr : &accentBr);

            if (isOut) {
                float bw = 82.0f * s;
                float bh = 22.0f * s;
                float bx = pad + boxW - bw - 10.0f * s;
                float by = curY + (rowH - bh) * 0.5f;
                SolidBrush outBg(toGdiColor(pal.badgeFoldedBg));
                g.FillRectangle(&outBg, bx, by, bw, bh);
                RectF oRc(bx, by, bw, bh);
                g.DrawString(diceMeta.c_str(), -1, &smallBold, oRc, &sfCenter, &secondaryBr);
            } else {
                float dy = curY + (rowH - oppDieSz) * 0.5f;
                float totalW = o.numDice * oppDieSz + (o.numDice - 1) * oppDieGap;
                float dx0 = diceRightEdge - totalW;
                for (int d = 0; d < o.numDice; ++d) {
                    bool hi = (m_state.bidQuantity > 0 && o.dice[d] == m_state.bidFace);
                    drawDieFace(g, o.dice[d], pal, dx0 + d * (oppDieSz + oppDieGap), dy, oppDieSz, s, hi);
                }
            }

            curY += rowH + (idx + 1 < m_state.opponents.size() ? rowGap : 0.0f);
        }
    }

    curY += pad * 0.7f;

    bool hasActiveBid = (m_state.bidQuantity > 0 && m_state.bidFace >= 1 && m_state.bidFace <= 6);
    bool isHumanLastBidder = (m_state.hasHuman && m_state.lastBidderPlayerIndex == m_state.human.playerIndex);

    if (cfg.showHandStrength && hasActiveBid) {
        Color footBg = toGdiColor(pal.footerNeutralBg);
        Color footBorder = toGdiColor(pal.footerNeutralBorder);
        std::wstring verdict;

        if (m_state.summary.verdict == BidVerdict::Bluff) {
            footBg = toGdiColor(isHumanLastBidder ? pal.footerLoseBg : pal.footerWinBg);
            footBorder = toGdiColor(isHumanLastBidder ? pal.footerLoseBorder : pal.footerWinBorder);
            verdict = i18n.get(isHumanLastBidder ? "liars_dice.verdict.your_bid_bluff" : "liars_dice.verdict.call_bluff");
        } else if (m_state.summary.verdict == BidVerdict::Exact) {
            footBg = toGdiColor(pal.footerWinBg);
            footBorder = toGdiColor(pal.footerWinBorder);
            verdict = i18n.get(isHumanLastBidder ? "liars_dice.verdict.your_bid_exact" : "liars_dice.verdict.call_spot_on");
        } else {
            footBg = toGdiColor(isHumanLastBidder ? pal.footerWinBg : pal.footerTieBg);
            footBorder = toGdiColor(isHumanLastBidder ? pal.footerWinBorder : pal.footerTieBorder);
            verdict = i18n.get(isHumanLastBidder ? "liars_dice.verdict.your_bid_safe" : "liars_dice.verdict.true_raise");
        }

        SolidBrush fBr(footBg);
        g.FillRectangle(&fBr, pad, curY, boxW, footerH);
        Pen fPen(footBorder, 1.2f * s);
        g.DrawRectangle(&fPen, pad, curY, boxW, footerH);

        std::wstring line1 = i18n.get("liars_dice.bid_prefix")
                           + std::to_wstring(m_state.bidQuantity) + L"x ["
                           + std::to_wstring(m_state.bidFace) + L"]   |   "
                           + i18n.get("liars_dice.actual_prefix")
                           + std::to_wstring(m_state.summary.bidActualCount) + L"x ["
                           + std::to_wstring(m_state.bidFace) + L"]";
        RectF lhRc(pad + 10.0f * s, curY + 3.0f * s, boxW - 20.0f * s, 19.0f * s);
        g.DrawString(line1.c_str(), -1, &nameFont, lhRc, &sfLeft, &primaryBr);

        RectF lvRc(pad + 10.0f * s, curY + 22.0f * s, boxW - 20.0f * s, 19.0f * s);
        g.DrawString(verdict.c_str(), -1, &smallBold, lvRc, &sfLeft, &accentBr);
    } else {
        SolidBrush fBr(toGdiColor(pal.footerNeutralBg));
        g.FillRectangle(&fBr, pad, curY, boxW, footerH);
        Pen fPen(toGdiColor(pal.footerNeutralBorder), 1.2f * s);
        g.DrawRectangle(&fPen, pad, curY, boxW, footerH);

        std::wstring line1;
        if (m_state.summary.bestFace > 0) {
            line1 = i18n.get("liars_dice.best_on_table")
                  + std::to_wstring(m_state.summary.bestFaceCount) + L"x ["
                  + std::to_wstring(m_state.summary.bestFace) + L"]";
        } else {
            line1 = i18n.get("liars_dice.waiting");
        }
        RectF lhRc(pad + 10.0f * s, curY + 3.0f * s, boxW - 20.0f * s, 19.0f * s);
        g.DrawString(line1.c_str(), -1, &nameFont, lhRc, &sfLeft, &secondaryBr);

        std::wstring tipTxt = i18n.get("liars_dice.footer_tip");
        RectF lvRc(pad + 10.0f * s, curY + 22.0f * s, boxW - 20.0f * s, 19.0f * s);
        g.DrawString(tipTxt.c_str(), -1, &subFont, lvRc, &sfLeft, &mutedBr);
    }
}
