#include "games/blackjack/blackjack_game.hpp"
#include "core/draw_primitives.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <string>

namespace {

using namespace Gdiplus;
using DrawPrimitives::drawPanelFrame;
using DrawPrimitives::drawPlayingCard;
using DrawPrimitives::hashMix;
using DrawPrimitives::toGdiColor;

/**
 * Verified script hash and static stack slot constants for
 * $/content/mini_games/blackjack01/blackjack01 in RDR1 (PC x64).
 */
constexpr uint32_t kBlackjack01Hash   = 0x200860F0u;
constexpr size_t   kMinStackSlots     = 1024;
constexpr size_t   kReadStackSlots    = 972;

constexpr int kSlotMinBet             = 94;
constexpr int kSlotDealerBase         = 110;
constexpr int kSlotDealerHandsCount   = 144;
constexpr int kSlotDealerHand0Cap     = 146;

constexpr int kSlotPlayersArrCount    = 294;
constexpr int kSlotPlayersBase        = 296;
constexpr int kPlayerStride           = 174;

constexpr int kActorOffNameStr        = 2;
constexpr int kActorOffHand0Cards     = 38;
constexpr int kActorOffHand0NumCards  = 80;
constexpr int kActorOffHand0Bet       = 82;
constexpr int kActorOffHand1Cards     = 88;
constexpr int kActorOffHand1NumCards  = 130;
constexpr int kActorOffHand1Bet       = 132;
constexpr int kActorOffNumActiveHands = 136;
constexpr int kActorOffCurHandIdx     = 137;
constexpr int kActorOffChips          = 139;

constexpr int kSlotSeatsArrCount      = 818;
constexpr int kSlotSeatsBase          = 820;
constexpr int kSeatStride             = 10;
constexpr int kSeatOffOccupied        = 0;
constexpr int kSeatOffPlayerIdx       = 1;

constexpr int kSlotCurSeat            = 851;
constexpr int kSlotHumanSeat          = 852;
constexpr int kSlotFirstSeat          = 853;

constexpr int kSlotDeckArrCount       = 854;
constexpr int kSlotDeckBase           = 856;
constexpr int kSlotDeckNextIdx        = 960;
constexpr int kSlotGamePhase          = 962;

/**
 * Structural validator verifying expected static array sizes inside blackjack01's stack.
 */
bool validateBlackjackStack(const int32_t* stk, size_t stackSize) {
    if (stackSize < kMinStackSlots) return false;
    return stk[kSlotDealerHandsCount] == 2 &&
           stk[kSlotDealerHand0Cap] == 10 &&
           stk[kSlotPlayersArrCount] == 3 &&
           stk[kSlotSeatsArrCount] == 3 &&
           stk[kSlotDeckArrCount] == 52;
}

/**
 * Checks whether the player struct at baseSlot stores the human player marker "BJ_Player_Name".
 */
bool isHumanPlayerStruct(const int32_t* v, int baseSlot) {
    const char* nameBytes = reinterpret_cast<const char*>(&v[baseSlot + kActorOffNameStr]);
    return std::strncmp(nameBytes, "BJ_Player_Name", 14) == 0;
}

/**
 * Reads a BlackjackHand (up to 10 cards and bet) from the raw stack slice.
 */
BlackjackHand readHand(const int32_t* v, int cardsBaseSlot, int numCardsSlot, int betSlot) {
    BlackjackHand h;
    h.bet = std::max(0, v[betSlot]);
    int nc = std::clamp(v[numCardsSlot], 0, 10);
    h.numCards = 0;
    for (int i = 0; i < nc; ++i) {
        PlayingCard c{ v[cardsBaseSlot + 2 * i], v[cardsBaseSlot + 2 * i + 1] };
        if (c.isValid()) {
            h.cards[h.numCards++] = c;
        }
    }
    h.eval = BlackjackEval::evaluate(h.cards, h.numCards);
    return h;
}

/**
 * Formats a Blackjack hand total with localized Soft, Bust, or Blackjack annotations.
 */
std::wstring formatHandTotal(const BlackjackHandEval& ev, const I18n& i18n) {
    if (ev.cardCount == 0) {
        return L"--";
    }
    if (ev.isNaturalBlackjack) {
        return L"21 (" + i18n.get("blackjack.status.blackjack") + L")";
    }
    if (ev.isBust) {
        return std::to_wstring(ev.total) + L" (" + i18n.get("blackjack.status.bust") + L")";
    }
    if (ev.isSoft) {
        return std::to_wstring(ev.total) + L" (" + i18n.get("blackjack.status.soft") + L")";
    }
    return std::to_wstring(ev.total);
}

/**
 * Formats a projected dealer total transition such as "14 -> 24" when simulated.
 */
std::wstring formatDealerProjection(
    const BlackjackHandEval& startEv,
    const BlackjackOracleResult& oracle,
    bool showOracle,
    const I18n& i18n)
{
    if (!showOracle || !oracle.valid || startEv.cardCount == 0) {
        return formatHandTotal(startEv, i18n);
    }
    if (oracle.bestDealerFinalTotal <= 0 || oracle.bestDealerFinalTotal == startEv.total) {
        return formatHandTotal(startEv, i18n);
    }
    std::wstring s = std::to_wstring(startEv.total) + L" \u2192 " + std::to_wstring(oracle.bestDealerFinalTotal);
    if (oracle.bestDealerBusts) {
        s += L" (" + i18n.get("blackjack.status.bust") + L")";
    }
    return s;
}

/**
 * Draws a horizontal strip of playing cards right-aligned within [maxRight - totalW, maxRight],
 * automatically tightening overlap when more than five cards are held.
 */
void drawCardStrip(
    Graphics& g,
    const PlayingCard* cards,
    int count,
    const ThemePalette& pal,
    float rightEdge,
    float y,
    float cw,
    float ch,
    float maxWidth,
    float scale,
    bool isPeek)
{
    if (count <= 0) return;
    float gap = 5.0f * scale;
    float step = cw + gap;
    float totalW = cw + (count - 1) * step;
    if (totalW > maxWidth && count > 1) {
        step = (maxWidth - cw) / static_cast<float>(count - 1);
        totalW = maxWidth;
    }
    float x0 = rightEdge - totalW;
    for (int i = 0; i < count; ++i) {
        drawPlayingCard(g, cards[i], pal, x0 + i * step, y, cw, ch, scale, isPeek);
    }
}

}

bool BlackjackGame::poll(const RdrEngine& engine) {
    BlackjackTableState st;
    if (!engine.isInitialized()) {
        m_state = st;
        return false;
    }

    std::array<int32_t, kReadStackSlots> v{};
    if (!engine.copyScriptStack(kBlackjack01Hash, kMinStackSlots, validateBlackjackStack, v.data(), v.size())) {
        m_state = st;
        return false;
    }

    int humanSeat = std::clamp(v[kSlotHumanSeat], 0, 2);
    int humanPlayerIdx = -1;
    if (v[kSlotSeatsBase + humanSeat * kSeatStride + kSeatOffOccupied] != 0) {
        int cand = v[kSlotSeatsBase + humanSeat * kSeatStride + kSeatOffPlayerIdx];
        if (cand >= 0 && cand < 3 && isHumanPlayerStruct(v.data(), kSlotPlayersBase + cand * kPlayerStride)) {
            humanPlayerIdx = cand;
        }
    }
    if (humanPlayerIdx < 0) {
        for (int s = 0; s < 3; ++s) {
            if (v[kSlotSeatsBase + s * kSeatStride + kSeatOffOccupied] == 0) continue;
            int pidx = v[kSlotSeatsBase + s * kSeatStride + kSeatOffPlayerIdx];
            if (pidx >= 0 && pidx < 3 && isHumanPlayerStruct(v.data(), kSlotPlayersBase + pidx * kPlayerStride)) {
                humanSeat = s;
                humanPlayerIdx = pidx;
                break;
            }
        }
    }
    if (humanPlayerIdx < 0) {
        m_state = st;
        return false;
    }

    int hb = kSlotPlayersBase + humanPlayerIdx * kPlayerStride;
    st.inBlackjackGame = true;
    st.gamePhase = v[kSlotGamePhase];
    st.curSeat = std::clamp(v[kSlotCurSeat], 0, 2);
    st.humanSeat = humanSeat;
    st.isHumanTurn = (st.gamePhase == 2 && st.curSeat == humanSeat);
    st.activeHandIndex = std::clamp(v[hb + kActorOffCurHandIdx], 0, 1);

    st.dealerChips = std::max(0, v[kSlotDealerBase + kActorOffChips]);
    st.dealerHand = readHand(
        v.data(),
        kSlotDealerBase + kActorOffHand0Cards,
        kSlotDealerBase + kActorOffHand0NumCards,
        kSlotDealerBase + kActorOffHand0Bet);

    st.humanChips = std::max(0, v[hb + kActorOffChips]);
    st.playerHands[0] = readHand(
        v.data(),
        hb + kActorOffHand0Cards,
        hb + kActorOffHand0NumCards,
        hb + kActorOffHand0Bet);
    st.playerHands[1] = readHand(
        v.data(),
        hb + kActorOffHand1Cards,
        hb + kActorOffHand1NumCards,
        hb + kActorOffHand1Bet);

    int deckIdx = v[kSlotDeckNextIdx];
    st.deckNextIdx = deckIdx;

    BlackjackSimInput simIn;
    simIn.gamePhase = st.gamePhase;
    simIn.firstSeat = std::clamp(v[kSlotFirstSeat], 0, 2);
    simIn.curSeat = st.curSeat;
    simIn.humanSeat = st.humanSeat;
    simIn.minBet = std::max(1, v[kSlotMinBet]);
    simIn.deckNextIdx = deckIdx;

    for (int i = 0; i < 52; ++i) {
        simIn.deck[i] = PlayingCard{ v[kSlotDeckBase + 2 * i], v[kSlotDeckBase + 2 * i + 1] };
    }

    if (deckIdx >= 0 && deckIdx < 52) {
        st.nextDeckCount = 0;
        for (int i = 0; i < 5 && (deckIdx + i) < 52; ++i) {
            PlayingCard c = simIn.deck[deckIdx + i];
            if (c.isValid()) {
                st.nextDeckCards[st.nextDeckCount++] = c;
            }
        }
    }

    simIn.dealerNumCards = st.dealerHand.numCards;
    for (int i = 0; i < st.dealerHand.numCards; ++i) {
        simIn.dealerCards[i] = st.dealerHand.cards[i];
    }

    for (int s = 0; s < 3; ++s) {
        BlackjackSimSeat& ss = simIn.seats[s];
        ss.occupied = (v[kSlotSeatsBase + s * kSeatStride + kSeatOffOccupied] != 0);
        if (!ss.occupied) continue;
        int pidx = v[kSlotSeatsBase + s * kSeatStride + kSeatOffPlayerIdx];
        if (pidx < 0 || pidx >= 3) {
            ss.occupied = false;
            continue;
        }
        int pb = kSlotPlayersBase + pidx * kPlayerStride;
        BlackjackHand h0 = readHand(v.data(), pb + kActorOffHand0Cards, pb + kActorOffHand0NumCards, pb + kActorOffHand0Bet);
        BlackjackHand h1 = readHand(v.data(), pb + kActorOffHand1Cards, pb + kActorOffHand1NumCards, pb + kActorOffHand1Bet);

        ss.chips = std::max(0, v[pb + kActorOffChips]);
        ss.numActiveHands = std::clamp(v[pb + kActorOffNumActiveHands], 0, 2);
        ss.curHandIdx = std::clamp(v[pb + kActorOffCurHandIdx], 0, 1);
        ss.numCards[0] = h0.numCards;
        ss.numCards[1] = h1.numCards;
        ss.bet[0] = h0.bet;
        ss.bet[1] = h1.bet;
        for (int i = 0; i < h0.numCards; ++i) ss.cards[0][i] = h0.cards[i];
        for (int i = 0; i < h1.numCards; ++i) ss.cards[1][i] = h1.cards[i];

        if (st.gamePhase == 0) {
            ss.participating = (ss.chips > 0 || ss.bet[0] > 0);
        } else {
            ss.participating = (ss.bet[0] > 0 || ss.numCards[0] > 0);
        }
        if (ss.participating && ss.numActiveHands < 1) {
            ss.numActiveHands = (ss.numCards[1] > 0) ? 2 : 1;
        }
    }

    st.oracle = BlackjackEval::solveTable(simIn);

    m_state = st;
    return true;
}

uint64_t BlackjackGame::stateHash(const ModConfig& cfg) const {
    uint64_t h = 0x517CC1B727220A95ULL;
    hashMix(h, cfg.showNextBoardCards ? 1 : 0);
    hashMix(h, cfg.showHandStrength ? 1 : 0);
    hashMix(h, m_state.isHumanTurn ? 1 : 0);
    hashMix(h, static_cast<uint64_t>(m_state.gamePhase));
    hashMix(h, static_cast<uint64_t>(m_state.curSeat));
    hashMix(h, static_cast<uint64_t>(m_state.humanSeat));
    hashMix(h, static_cast<uint64_t>(m_state.activeHandIndex));
    hashMix(h, static_cast<uint64_t>(m_state.humanChips));
    hashMix(h, static_cast<uint64_t>(m_state.deckNextIdx));

    auto mixHand = [&](const BlackjackHand& bh) {
        hashMix(h, static_cast<uint64_t>(bh.numCards));
        hashMix(h, static_cast<uint64_t>(bh.bet));
        for (int i = 0; i < bh.numCards; ++i) {
            hashMix(h, static_cast<uint64_t>((bh.cards[i].rank + 1) * 8 + bh.cards[i].suit));
        }
    };

    mixHand(m_state.dealerHand);
    mixHand(m_state.playerHands[0]);
    mixHand(m_state.playerHands[1]);

    if (cfg.showNextBoardCards) {
        const auto& orc = m_state.oracle;
        hashMix(h, orc.valid ? 1 : 0);
        hashMix(h, orc.isPreBet ? 1 : 0);
        hashMix(h, orc.isInsurance ? 1 : 0);
        hashMix(h, orc.isWaitingOtherTurn ? 1 : 0);
        hashMix(h, orc.isAfterHumanTurn ? 1 : 0);
        hashMix(h, static_cast<uint64_t>(orc.bestAction));
        hashMix(h, static_cast<uint64_t>(orc.bestOutcome));
        hashMix(h, static_cast<uint64_t>(orc.bestNetHalfUnits + 100));
        hashMix(h, static_cast<uint64_t>(orc.bestDealerFinalTotal));
        hashMix(h, static_cast<uint64_t>(orc.bestHumanNextTotal));
        hashMix(h, static_cast<uint64_t>(orc.yourTurnDeckIdx));
        hashMix(h, static_cast<uint64_t>(orc.yourTurnNextCount));
        for (int i = 0; i < orc.yourTurnNextCount; ++i) {
            hashMix(h, static_cast<uint64_t>((orc.yourTurnNextCards[i].rank + 1) * 8 + orc.yourTurnNextCards[i].suit));
        }
        for (int i = 0; i < orc.previewDealerCount; ++i) {
            hashMix(h, static_cast<uint64_t>((orc.previewDealerCards[i].rank + 1) * 8 + orc.previewDealerCards[i].suit));
        }
        for (int i = 0; i < orc.previewHumanCount; ++i) {
            hashMix(h, static_cast<uint64_t>((orc.previewHumanCards[i].rank + 1) * 8 + orc.previewHumanCards[i].suit));
        }
    }
    return h;
}

void BlackjackGame::measurePanel(float s, const ModConfig&, float& outW, float& outH) const {
    const float pad = 12.0f * s;
    const float headerH = 34.0f * s;
    const float dealerH = 68.0f * s;
    const float deckH = 68.0f * s;
    const float handH = 62.0f * s;
    const float rowGap = 6.0f * s;
    const float footerH = 46.0f * s;

    int playerHandRows = (m_state.playerHands[1].numCards > 0) ? 2 : 1;
    outW = 456.0f * s;
    outH = headerH + pad * 0.7f
         + dealerH + pad * 0.6f
         + deckH + pad * 0.6f
         + playerHandRows * handH + (playerHandRows - 1) * rowGap
         + pad * 0.7f + footerH + pad * 0.6f;
}

void BlackjackGame::render(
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
    const float dealerH = 68.0f * s;
    const float deckH = 68.0f * s;
    const float handH = 62.0f * s;
    const float rowGap = 6.0f * s;
    const float footerH = 46.0f * s;

    std::wstring titleTxt = i18n.get("blackjack.title");
    std::wstring hotkeysStr = i18n.get(cfg.showNextBoardCards ? "common.hotkey_hide_peek_on" : "common.hotkey_hide_peek_off");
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

    float curY = headerH + pad * 0.7f;
    const float boxW = panelW - pad * 2.0f;
    const float cw = 36.0f * s;
    const float ch = 50.0f * s;
    const float cgap = 5.0f * s;
    const float fiveCardsW = 5 * cw + 4 * cgap;
    const float cardsRightEdge = panelW - pad - 8.0f * s;
    const float leftColW = boxW - fiveCardsW - 22.0f * s;

    const auto& orc = m_state.oracle;
    const bool useOracle = cfg.showNextBoardCards && orc.valid;
    const bool showPreBetPreview = useOracle && orc.isPreBet;

    SolidBrush dealerBgBr(toGdiColor(pal.boardBg));
    g.FillRectangle(&dealerBgBr, pad, curY, boxW, dealerH);
    Pen dealerPen(toGdiColor(pal.boardBorder), 1.0f * s);
    g.DrawRectangle(&dealerPen, pad, curY, boxW, dealerH);

    std::wstring dealerLabel = showPreBetPreview
        ? i18n.get("blackjack.dealer_preview")
        : i18n.get("blackjack.dealer");
    RectF dlRc(pad + 9.0f * s, curY + 8.0f * s, leftColW, 20.0f * s);
    g.DrawString(dealerLabel.c_str(), -1, &nameFont, dlRc, &sfLeft, &primaryBr);

    const BlackjackHandEval& shownDealerEv = (showPreBetPreview || (useOracle && m_state.dealerHand.numCards < 2))
        ? orc.previewDealerEval
        : m_state.dealerHand.eval;
    std::wstring dealerTotalTxt = i18n.get("blackjack.total_prefix")
        + formatDealerProjection(shownDealerEv, orc, useOracle, i18n);
    RectF dtRc(pad + 9.0f * s, curY + 32.0f * s, leftColW, 22.0f * s);
    g.DrawString(dealerTotalTxt.c_str(), -1, &smallBold, dtRc, &sfLeft, &accentBr);

    float dCardY = curY + (dealerH - ch) * 0.5f;
    if (m_state.dealerHand.numCards > 0) {
        drawCardStrip(g, m_state.dealerHand.cards, m_state.dealerHand.numCards, pal,
                      cardsRightEdge, dCardY, cw, ch, fiveCardsW, s, false);
    } else if (showPreBetPreview && orc.previewDealerCount > 0) {
        drawCardStrip(g, orc.previewDealerCards, orc.previewDealerCount, pal,
                      cardsRightEdge, dCardY, cw, ch, fiveCardsW, s, true);
    } else {
        for (int i = 0; i < 2; ++i) {
            float cx = cardsRightEdge - (2 - i) * cw - (1 - i) * cgap;
            SolidBrush emptyBr(toGdiColor(pal.cardEmptyBg));
            g.FillRectangle(&emptyBr, cx, dCardY, cw, ch);
            Pen emptyPen(toGdiColor(pal.cardEmptyBorder), 1.0f * s);
            g.DrawRectangle(&emptyPen, cx, dCardY, cw, ch);
        }
    }

    curY += dealerH + pad * 0.6f;

    int activeIdx = (m_state.playerHands[1].numCards > 0 && m_state.activeHandIndex == 1) ? 1 : 0;
    const BlackjackHand& activeHand = m_state.playerHands[activeIdx];

    const PlayingCard* displayNextCards = useOracle ? orc.yourTurnNextCards : m_state.nextDeckCards;
    int displayNextCount = useOracle ? orc.yourTurnNextCount : m_state.nextDeckCount;
    bool hasNextCard = cfg.showNextBoardCards && displayNextCount > 0;

    BlackjackHandEval hitProj{};
    if (hasNextCard) {
        if (activeHand.numCards > 0) {
            hitProj = BlackjackEval::evaluateWithHit(activeHand.cards, activeHand.numCards, displayNextCards[0]);
        } else if (showPreBetPreview && orc.previewHumanCount > 0) {
            hitProj = BlackjackEval::evaluateWithHit(orc.previewHumanCards, orc.previewHumanCount, displayNextCards[0]);
        }
    }

    SolidBrush deckBgBr(toGdiColor(pal.rowBg));
    g.FillRectangle(&deckBgBr, pad, curY, boxW, deckH);
    Pen deckPen(toGdiColor(pal.rowBorder), 1.0f * s);
    g.DrawRectangle(&deckPen, pad, curY, boxW, deckH);

    std::wstring deckTitle;
    if (!cfg.showNextBoardCards) {
        deckTitle = i18n.get("blackjack.next_cards");
    } else if (useOracle && orc.isAfterHumanTurn) {
        deckTitle = i18n.get("blackjack.next_cards_dealer");
    } else if (useOracle) {
        deckTitle = i18n.get("blackjack.next_cards_your_turn");
    } else {
        deckTitle = i18n.get("blackjack.next_cards");
    }
    RectF dkTitleRc(pad + 9.0f * s, curY + 8.0f * s, leftColW, 20.0f * s);
    g.DrawString(deckTitle.c_str(), -1, &subFont, dkTitleRc, &sfLeft, &secondaryBr);

    std::wstring hitLine;
    if (!cfg.showNextBoardCards) {
        hitLine = i18n.get("blackjack.peek_hint");
    } else if (useOracle && orc.isAfterHumanTurn) {
        hitLine = i18n.get("blackjack.dealer_final_prefix") + std::to_wstring(orc.bestDealerFinalTotal);
        if (orc.bestDealerBusts) {
            hitLine += L" (" + i18n.get("blackjack.status.bust") + L")";
        }
    } else if (hitProj.cardCount > 0) {
        hitLine = i18n.get("blackjack.if_hit_prefix") + formatHandTotal(hitProj, i18n);
    } else {
        hitLine = i18n.get("blackjack.status.waiting_deal");
    }
    RectF hitRc(pad + 9.0f * s, curY + 32.0f * s, leftColW, 22.0f * s);
    g.DrawString(hitLine.c_str(), -1, &smallBold, hitRc, &sfLeft, cfg.showNextBoardCards ? &primaryBr : &mutedBr);

    float nCardY = curY + (deckH - ch) * 0.5f;
    float bx = cardsRightEdge - fiveCardsW;
    for (int i = 0; i < 5; ++i) {
        float cx = bx + i * (cw + cgap);
        if (cfg.showNextBoardCards && i < displayNextCount) {
            drawPlayingCard(g, displayNextCards[i], pal, cx, nCardY, cw, ch, s, true);
        } else {
            SolidBrush emptyBr(toGdiColor(pal.cardEmptyBg));
            g.FillRectangle(&emptyBr, cx, nCardY, cw, ch);
            Pen emptyPen(toGdiColor(pal.cardEmptyBorder), 1.0f * s);
            g.DrawRectangle(&emptyPen, cx, nCardY, cw, ch);
        }
    }

    curY += deckH + pad * 0.6f;

    int handRows = (m_state.playerHands[1].numCards > 0) ? 2 : 1;
    for (int hIdx = 0; hIdx < handRows; ++hIdx) {
        const BlackjackHand& bh = m_state.playerHands[hIdx];
        bool isCurrent = (m_state.isHumanTurn && hIdx == activeIdx && bh.numCards > 0);
        bool isPreviewRow = (hIdx == 0 && bh.numCards == 0 && showPreBetPreview && orc.previewHumanCount > 0);

        SolidBrush rowBr(toGdiColor(isCurrent ? pal.rowTurnBg : pal.rowBg));
        g.FillRectangle(&rowBr, pad, curY, boxW, handH);
        Pen rowPen(toGdiColor(isCurrent ? pal.rowTurnBorder : pal.rowBorder), isCurrent ? std::max(1.2f, 1.5f * s) : 1.0f * s);
        g.DrawRectangle(&rowPen, pad, curY, boxW, handH);

        std::wstring handLabel;
        if (isPreviewRow) {
            handLabel = i18n.get("blackjack.your_hand_preview");
        } else if (handRows == 1) {
            handLabel = i18n.get("blackjack.your_hand");
        } else {
            handLabel = i18n.get("blackjack.split_hand_prefix") + std::to_wstring(hIdx + 1);
        }
        if (isCurrent) {
            handLabel += L"  \u25C0";
        }
        RectF hlRc(pad + 9.0f * s, curY + 6.0f * s, leftColW, 21.0f * s);
        g.DrawString(handLabel.c_str(), -1, &nameFont, hlRc, &sfLeft, &primaryBr);

        const BlackjackHandEval& rowEv = isPreviewRow ? orc.previewHumanEval : bh.eval;
        std::wstring handMeta = i18n.get("blackjack.total_prefix") + formatHandTotal(rowEv, i18n);
        if (bh.bet > 0) {
            handMeta += L"  (" + i18n.get("blackjack.bet_prefix") + std::to_wstring(bh.bet) + L")";
        }
        RectF hmRc(pad + 9.0f * s, curY + 32.0f * s, leftColW, 20.0f * s);
        g.DrawString(handMeta.c_str(), -1, &subFont, hmRc, &sfLeft, &accentBr);

        float pCardY = curY + (handH - ch) * 0.5f;
        if (bh.numCards > 0) {
            drawCardStrip(g, bh.cards, bh.numCards, pal,
                          cardsRightEdge, pCardY, cw, ch, fiveCardsW, s, false);
        } else if (isPreviewRow) {
            drawCardStrip(g, orc.previewHumanCards, orc.previewHumanCount, pal,
                          cardsRightEdge, pCardY, cw, ch, fiveCardsW, s, true);
        } else {
            for (int i = 0; i < 2; ++i) {
                float cx = cardsRightEdge - (2 - i) * cw - (1 - i) * cgap;
                SolidBrush emptyBr(toGdiColor(pal.cardEmptyBg));
                g.FillRectangle(&emptyBr, cx, pCardY, cw, ch);
                Pen emptyPen(toGdiColor(pal.cardEmptyBorder), 1.0f * s);
                g.DrawRectangle(&emptyPen, cx, pCardY, cw, ch);
            }
        }

        curY += handH + (hIdx + 1 < handRows ? rowGap : 0.0f);
    }

    curY += pad * 0.7f;

    const BlackjackHandEval& myEv = (activeHand.numCards > 0) ? activeHand.eval : orc.previewHumanEval;
    const BlackjackHandEval& dlrEv = (m_state.dealerHand.numCards > 0) ? m_state.dealerHand.eval : orc.previewDealerEval;

    if (cfg.showHandStrength && useOracle) {
        Color footBg = toGdiColor(pal.footerNeutralBg);
        Color footBorder = toGdiColor(pal.footerNeutralBorder);
        std::wstring verdict;

        if (orc.isPreBet) {
            if (orc.dealerHasNaturalBlackjack && !orc.humanHasNaturalBlackjack) {
                footBg = toGdiColor(pal.footerLoseBg);
                footBorder = toGdiColor(pal.footerLoseBorder);
                verdict = i18n.get("blackjack.oracle.bet_min_dealer_bj");
            } else if (orc.bestNetHalfUnits >= 4) {
                footBg = toGdiColor(pal.footerWinBg);
                footBorder = toGdiColor(pal.footerWinBorder);
                verdict = i18n.get("blackjack.oracle.bet_max_double");
            } else if (orc.bestNetHalfUnits == 3) {
                footBg = toGdiColor(pal.footerWinBg);
                footBorder = toGdiColor(pal.footerWinBorder);
                verdict = i18n.get("blackjack.oracle.bet_max_bj");
            } else if (orc.bestNetHalfUnits > 0) {
                footBg = toGdiColor(pal.footerWinBg);
                footBorder = toGdiColor(pal.footerWinBorder);
                verdict = i18n.get("blackjack.oracle.bet_max_win");
            } else if (orc.bestNetHalfUnits == 0) {
                footBg = toGdiColor(pal.footerTieBg);
                footBorder = toGdiColor(pal.footerTieBorder);
                verdict = i18n.get("blackjack.oracle.bet_min_push");
            } else {
                footBg = toGdiColor(pal.footerLoseBg);
                footBorder = toGdiColor(pal.footerLoseBorder);
                verdict = i18n.get("blackjack.oracle.bet_min_lose");
            }
        } else if (orc.isInsurance) {
            if (orc.dealerHasNaturalBlackjack && orc.humanHasNaturalBlackjack) {
                footBg = toGdiColor(pal.footerWinBg);
                footBorder = toGdiColor(pal.footerWinBorder);
                verdict = i18n.get("blackjack.oracle.insurance_even_money");
            } else if (orc.dealerHasNaturalBlackjack) {
                footBg = toGdiColor(pal.footerTieBg);
                footBorder = toGdiColor(pal.footerTieBorder);
                verdict = i18n.get("blackjack.oracle.insurance_take");
            } else {
                footBg = toGdiColor(pal.footerWinBg);
                footBorder = toGdiColor(pal.footerWinBorder);
                verdict = i18n.get("blackjack.oracle.insurance_decline");
            }
        } else if (orc.isAfterHumanTurn) {
            if (orc.bestOutcome == BlackjackOutcome::Win) {
                footBg = toGdiColor(pal.footerWinBg);
                footBorder = toGdiColor(pal.footerWinBorder);
                verdict = orc.bestDealerBusts
                    ? i18n.get("blackjack.verdict.dealer_bust")
                    : i18n.get("blackjack.oracle.result_win");
            } else if (orc.bestOutcome == BlackjackOutcome::Push) {
                footBg = toGdiColor(pal.footerTieBg);
                footBorder = toGdiColor(pal.footerTieBorder);
                verdict = i18n.get("blackjack.verdict.tie");
            } else {
                footBg = toGdiColor(pal.footerLoseBg);
                footBorder = toGdiColor(pal.footerLoseBorder);
                verdict = myEv.isBust
                    ? i18n.get("blackjack.verdict.bust")
                    : i18n.get("blackjack.oracle.result_lose");
            }
        } else {
            if (orc.bestOutcome == BlackjackOutcome::Win) {
                footBg = toGdiColor(pal.footerWinBg);
                footBorder = toGdiColor(pal.footerWinBorder);
            } else if (orc.bestOutcome == BlackjackOutcome::Push) {
                footBg = toGdiColor(pal.footerTieBg);
                footBorder = toGdiColor(pal.footerTieBorder);
            } else {
                footBg = toGdiColor(pal.footerLoseBg);
                footBorder = toGdiColor(pal.footerLoseBorder);
            }

            if (myEv.isBust) {
                verdict = i18n.get("blackjack.verdict.bust");
            } else if (orc.bestAction == BlackjackAction::Stand) {
                if (orc.bestOutcome == BlackjackOutcome::Win) {
                    verdict = orc.bestDealerBusts
                        ? i18n.get("blackjack.oracle.stand_dealer_busts")
                        : i18n.get("blackjack.oracle.stand_win");
                } else if (orc.bestOutcome == BlackjackOutcome::Push) {
                    verdict = i18n.get("blackjack.oracle.stand_push");
                } else {
                    verdict = i18n.get("blackjack.oracle.stand_lose");
                }
            } else if (orc.bestAction == BlackjackAction::Hit) {
                std::wstring nextTotStr = std::to_wstring(orc.bestHumanNextTotal);
                if (orc.bestOutcome == BlackjackOutcome::Win) {
                    verdict = i18n.get("blackjack.oracle.hit_prefix") + nextTotStr + i18n.get("blackjack.oracle.win_suffix");
                } else if (orc.bestOutcome == BlackjackOutcome::Push) {
                    verdict = i18n.get("blackjack.oracle.hit_prefix") + nextTotStr + i18n.get("blackjack.oracle.push_suffix");
                } else {
                    verdict = i18n.get("blackjack.oracle.hit_prefix") + nextTotStr + L")";
                }
            } else if (orc.bestAction == BlackjackAction::Double) {
                std::wstring nextTotStr = std::to_wstring(orc.bestHumanNextTotal);
                verdict = i18n.get("blackjack.oracle.double_prefix") + nextTotStr + i18n.get("blackjack.oracle.double_win_suffix");
            } else {
                verdict = (orc.bestOutcome == BlackjackOutcome::Win)
                    ? i18n.get("blackjack.oracle.split_win")
                    : i18n.get("blackjack.oracle.split_push");
            }
        }

        SolidBrush fBr(footBg);
        g.FillRectangle(&fBr, pad, curY, boxW, footerH);
        Pen fPen(footBorder, 1.2f * s);
        g.DrawRectangle(&fPen, pad, curY, boxW, footerH);

        std::wstring summaryLeft = orc.isPreBet
            ? i18n.get("blackjack.next_hand_prefix")
            : (i18n.get("blackjack.your_hand") + L": ");
        std::wstring summary = summaryLeft + formatHandTotal(myEv, i18n)
                             + L"   |   " + i18n.get("blackjack.dealer") + L": "
                             + formatDealerProjection(dlrEv, orc, true, i18n);
        RectF lhRc(pad + 10.0f * s, curY + 4.0f * s, boxW - 20.0f * s, 19.0f * s);
        g.DrawString(summary.c_str(), -1, &nameFont, lhRc, &sfLeft, &primaryBr);

        RectF lvRc(pad + 10.0f * s, curY + 23.0f * s, boxW - 20.0f * s, 19.0f * s);
        g.DrawString(verdict.c_str(), -1, &smallBold, lvRc, &sfLeft, &accentBr);
    } else if (cfg.showHandStrength && activeHand.eval.cardCount > 0 && m_state.dealerHand.eval.cardCount > 0) {
        Color footBg = toGdiColor(pal.footerNeutralBg);
        Color footBorder = toGdiColor(pal.footerNeutralBorder);
        std::wstring verdict;

        const BlackjackHandEval& curMyEv = activeHand.eval;
        const BlackjackHandEval& curDlrEv = m_state.dealerHand.eval;

        if (curMyEv.isBust) {
            footBg = toGdiColor(pal.footerLoseBg);
            footBorder = toGdiColor(pal.footerLoseBorder);
            verdict = i18n.get("blackjack.verdict.bust");
        } else if (curDlrEv.isBust) {
            footBg = toGdiColor(pal.footerWinBg);
            footBorder = toGdiColor(pal.footerWinBorder);
            verdict = i18n.get("blackjack.verdict.dealer_bust");
        } else if (curMyEv.total == 21) {
            if (curDlrEv.total == 21) {
                footBg = toGdiColor(pal.footerTieBg);
                footBorder = toGdiColor(pal.footerTieBorder);
                verdict = i18n.get("blackjack.verdict.tie");
            } else {
                footBg = toGdiColor(pal.footerWinBg);
                footBorder = toGdiColor(pal.footerWinBorder);
                verdict = i18n.get("blackjack.verdict.stand_21");
            }
        } else if (curMyEv.total > curDlrEv.total) {
            footBg = toGdiColor(pal.footerWinBg);
            footBorder = toGdiColor(pal.footerWinBorder);
            verdict = i18n.get("blackjack.verdict.ahead");
        } else if (curMyEv.total == curDlrEv.total) {
            footBg = toGdiColor(pal.footerTieBg);
            footBorder = toGdiColor(pal.footerTieBorder);
            verdict = i18n.get("blackjack.verdict.tie");
        } else {
            footBg = toGdiColor(pal.footerLoseBg);
            footBorder = toGdiColor(pal.footerLoseBorder);
            verdict = i18n.get("blackjack.verdict.behind");
        }

        SolidBrush fBr(footBg);
        g.FillRectangle(&fBr, pad, curY, boxW, footerH);
        Pen fPen(footBorder, 1.2f * s);
        g.DrawRectangle(&fPen, pad, curY, boxW, footerH);

        std::wstring summary = i18n.get("blackjack.your_hand") + L": " + formatHandTotal(curMyEv, i18n)
                             + L"   |   " + i18n.get("blackjack.dealer") + L": " + formatHandTotal(curDlrEv, i18n);
        RectF lhRc(pad + 10.0f * s, curY + 4.0f * s, boxW - 20.0f * s, 19.0f * s);
        g.DrawString(summary.c_str(), -1, &nameFont, lhRc, &sfLeft, &primaryBr);

        RectF lvRc(pad + 10.0f * s, curY + 23.0f * s, boxW - 20.0f * s, 19.0f * s);
        g.DrawString(verdict.c_str(), -1, &smallBold, lvRc, &sfLeft, &accentBr);
    } else {
        SolidBrush fBr(toGdiColor(pal.footerNeutralBg));
        g.FillRectangle(&fBr, pad, curY, boxW, footerH);
        Pen fPen(toGdiColor(pal.footerNeutralBorder), 1.2f * s);
        g.DrawRectangle(&fPen, pad, curY, boxW, footerH);

        std::wstring statusLine = (m_state.gamePhase == 0)
            ? i18n.get("blackjack.status.waiting_bet")
            : i18n.get("blackjack.status.waiting_deal");
        RectF lhRc(pad + 10.0f * s, curY + 4.0f * s, boxW - 20.0f * s, 19.0f * s);
        g.DrawString(statusLine.c_str(), -1, &nameFont, lhRc, &sfLeft, &secondaryBr);

        std::wstring tipTxt = (m_state.gamePhase == 0)
            ? i18n.get("blackjack.footer_tip_prebet")
            : i18n.get("blackjack.footer_tip");
        RectF lvRc(pad + 10.0f * s, curY + 23.0f * s, boxW - 20.0f * s, 19.0f * s);
        g.DrawString(tipTxt.c_str(), -1, &subFont, lvRc, &sfLeft, &mutedBr);
    }
}
