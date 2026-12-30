#include <iostream>
#include <cassert>
#include <filesystem>
#include <vector>
#include "games/poker/poker_eval.hpp"
#include "games/blackjack/blackjack_eval.hpp"
#include "games/liars_dice/liars_dice_eval.hpp"
#include "games/five_finger_fillet/fillet_eval.hpp"
#include "games/horseshoes/horseshoes_eval.hpp"
#include "games/arm_wrestling/arm_wrestling_eval.hpp"
#include "core/i18n.hpp"
#include "core/theme.hpp"
#include "core/rdr_input.hpp"

/**
 * Constructs a PokerCard from rank (0=2..12=A) and suit (0=Clubs..3=Spades).
 */
static PokerCard makeCard(int rank, int suit) {
    return PokerCard{rank, suit};
}

/**
 * Verifies Royal Flush outranks Straight Flush.
 */
static void testRoyalVsStraightFlush() {
    PokerCard rf[7] = { makeCard(12,3), makeCard(11,3), makeCard(10,3), makeCard(9,3), makeCard(8,3), makeCard(0,0), makeCard(1,1) };
    PokerCard sf[7] = { makeCard(11,2), makeCard(10,2), makeCard(9,2), makeCard(8,2), makeCard(7,2), makeCard(12,0), makeCard(0,1) };
    auto eRf = PokerEval::evaluate(rf, 7);
    auto eSf = PokerEval::evaluate(sf, 7);
    assert(eRf.category == HandCategory::RoyalFlush);
    assert(eSf.category == HandCategory::StraightFlush);
    assert(eRf.score > eSf.score);
}

/**
 * Verifies wheel straight (A-2-3-4-5) detection and comparison against a 6-high straight.
 */
static void testWheelVsSixHighStraight() {
    PokerCard wheel[7] = { makeCard(12,0), makeCard(0,1), makeCard(1,2), makeCard(2,3), makeCard(3,0), makeCard(9,1), makeCard(10,2) };
    PokerCard sixHi[7] = { makeCard(0,0), makeCard(1,1), makeCard(2,2), makeCard(3,3), makeCard(4,0), makeCard(9,1), makeCard(10,2) };
    auto eW = PokerEval::evaluate(wheel, 7);
    auto e6 = PokerEval::evaluate(sixHi, 7);
    assert(eW.category == HandCategory::Straight);
    assert(e6.category == HandCategory::Straight);
    assert(e6.score > eW.score);
}

/**
 * Verifies Full House tiebreaking when two three-of-a-kinds exist among seven cards.
 */
static void testFullHouseFromTwoTrips() {
    PokerCard fh1[7] = { makeCard(11,0), makeCard(11,1), makeCard(11,2), makeCard(10,0), makeCard(10,1), makeCard(10,2), makeCard(0,3) };
    PokerCard fh2[7] = { makeCard(10,0), makeCard(10,1), makeCard(10,2), makeCard(12,0), makeCard(12,1), makeCard(1,2), makeCard(0,3) };
    auto e1 = PokerEval::evaluate(fh1, 7);
    auto e2 = PokerEval::evaluate(fh2, 7);
    assert(e1.category == HandCategory::FullHouse);
    assert(e2.category == HandCategory::FullHouse);
    assert(e1.score > e2.score);
}

/**
 * Verifies kicker resolution on three-of-a-kind from a captured RDR1 Turn hand.
 */
static void testCapturedTurnThreeOfAKind() {
    PokerCard p0[6] = { makeCard(4,3), makeCard(0,2), makeCard(3,3), makeCard(3,2), makeCard(1,2), makeCard(3,0) };
    PokerCard p1[6] = { makeCard(0,3), makeCard(6,0), makeCard(3,3), makeCard(3,2), makeCard(1,2), makeCard(3,0) };
    auto e0 = PokerEval::evaluate(p0, 6);
    auto e1 = PokerEval::evaluate(p1, 6);
    assert(e0.category == HandCategory::ThreeOfAKind);
    assert(e1.category == HandCategory::ThreeOfAKind);
    assert(e1.score > e0.score);
}

/**
 * Verifies pocket pair versus high card on a captured RDR1 Flop hand.
 */
static void testCapturedFlopPocketPair() {
    PokerCard p0[5] = { makeCard(3,2), makeCard(6,1), makeCard(9,3), makeCard(1,1), makeCard(2,2) };
    PokerCard p1[5] = { makeCard(8,0), makeCard(8,1), makeCard(9,3), makeCard(1,1), makeCard(2,2) };
    auto e0 = PokerEval::evaluate(p0, 5);
    auto e1 = PokerEval::evaluate(p1, 5);
    assert(e0.category == HandCategory::HighCard);
    assert(e1.category == HandCategory::OnePair);
    assert(e1.score > e0.score);
}

/**
 * Verifies pre-flop two-card evaluation ordering (AA > KK > AK).
 */
static void testPreFlopTwoCardOrdering() {
    PokerCard aa[2] = { makeCard(12,0), makeCard(12,3) };
    PokerCard kk[2] = { makeCard(11,0), makeCard(11,3) };
    PokerCard ak[2] = { makeCard(12,0), makeCard(11,3) };
    auto eAA = PokerEval::evaluate(aa, 2);
    auto eKK = PokerEval::evaluate(kk, 2);
    auto eAK = PokerEval::evaluate(ak, 2);
    assert(eAA.category == HandCategory::OnePair);
    assert(eKK.category == HandCategory::OnePair);
    assert(eAK.category == HandCategory::HighCard);
    assert(eAA.score > eKK.score && eKK.score > eAK.score);
}

/**
 * Verifies exact score equality when the five-card board plays for both players.
 */
static void testSplitPotExactTie() {
    PokerCard a[7] = { makeCard(0,0), makeCard(1,1), makeCard(12,0), makeCard(12,1), makeCard(11,0), makeCard(11,1), makeCard(10,2) };
    PokerCard b[7] = { makeCard(2,2), makeCard(3,3), makeCard(12,0), makeCard(12,1), makeCard(11,0), makeCard(11,1), makeCard(10,2) };
    auto ea = PokerEval::evaluate(a, 7);
    auto eb = PokerEval::evaluate(b, 7);
    assert(ea.category == HandCategory::TwoPair);
    assert(ea.score == eb.score);
}

/**
 * Verifies strict JSON locale loading from lang/ files, error reporting on missing/invalid files,
 * and explicit missing-key markers without silent fallbacks.
 */
static void testI18nJsonLoader() {
    std::filesystem::path langDir = std::filesystem::path(PROJECT_SOURCE_DIR_W) / L"lang";

    I18n en;
    assert(en.loadFromFile((langDir / L"en_US.json").wstring()));
    assert(en.isLoaded());
    assert(en.get("poker.hand.straight") == L"Straight");
    assert(en.get("common.chips_suffix") == L" chips");
    assert(en.get("poker.projected_prefix") == L"Final: ");
    assert(en.get("poker.badge.you_beat") == L"LOSES TO YOU");
    assert(en.get("poker.badge.beats_you") == L"BEATS YOU");
    assert(en.get("poker.badge.tie") == L"TIES YOU");
    assert(en.get("nonexistent.key") == L"[MISSING: nonexistent.key]");

    I18n pt;
    assert(pt.loadFromFile((langDir / L"pt_BR.json").wstring()));
    assert(pt.isLoaded());
    assert(pt.get("poker.hand.straight") == L"Sequ\u00EAncia");
    assert(pt.get("common.chips_suffix") == L" fichas");
    assert(pt.get("poker.badge.you_beat") == L"PERDE PARA VOC\u00CA");
    assert(pt.get("poker.badge.beats_you") == L"GANHA DE VOC\u00CA");
    assert(pt.get("poker.badge.tie") == L"EMPATE");
    assert(pt.get("poker.verdict.best_hand_final") == L"VOC\u00CA VENCE NO FINAL");

    I18n missing;
    assert(!missing.loadFromFile((langDir / L"xx_YY.json").wstring()));
    assert(!missing.isLoaded());
    assert(!missing.lastError().empty());

    I18n broken;
    assert(!broken.parseJson("{\"k1\": \"unterminated"));
    assert(!broken.isLoaded());
    assert(!broken.lastError().empty());
}

/**
 * Verifies strict JSON theme loading, hex and rgb/rgba color parsing, and explicit errors.
 */
static void testThemeJsonLoader() {
    ThemeColor c{};
    assert(Theme::parseColor("#112233", c) && c.a == 255 && c.r == 0x11 && c.g == 0x22 && c.b == 0x33);
    assert(Theme::parseColor("#80AABBCC", c) && c.a == 0x80 && c.r == 0xAA && c.g == 0xBB && c.b == 0xCC);
    assert(Theme::parseColor("rgb(10, 20, 30)", c) && c.a == 255 && c.r == 10 && c.g == 20 && c.b == 30);
    assert(Theme::parseColor("rgba(10, 20, 30, 128)", c) && c.a == 128 && c.r == 10 && c.g == 20 && c.b == 30);
    assert(Theme::parseColor("rgba(10, 20, 30, 0.5)", c) && c.a == 128 && c.r == 10 && c.g == 20 && c.b == 30);
    assert(!Theme::parseColor("#12345", c));
    assert(!Theme::parseColor("rgb(300, 0, 0)", c));
    assert(!Theme::parseColor("notacolor", c));

    std::filesystem::path themeDir = std::filesystem::path(PROJECT_SOURCE_DIR_W) / L"themes";

    Theme neutral;
    assert(neutral.loadFromFile((themeDir / L"neutral.json").wstring()));
    assert(neutral.isLoaded());
    assert(neutral.palette().panelBg.a == 0xF5);
    assert(neutral.palette().cardBg.r == 0xFA);

    Theme saloon;
    assert(saloon.loadFromFile((themeDir / L"saloon.json").wstring()));
    assert(saloon.isLoaded());

    Theme missing;
    assert(!missing.loadFromFile((themeDir / L"does_not_exist.json").wstring()));
    assert(!missing.isLoaded());
    assert(!missing.lastError().empty());

    Theme incomplete;
    assert(!incomplete.parseJson("{\"panel.bg\": \"#FF000000\"}"));
    assert(!incomplete.isLoaded());
    assert(!incomplete.lastError().empty());
}

/**
 * Verifies Blackjack hand evaluation including soft Aces, natural 21, bust, and Hit projection.
 */
static void testBlackjackEvaluator() {
    PlayingCard bj[2] = { makeCard(12, 3), makeCard(11, 2) };
    auto eBj = BlackjackEval::evaluate(bj, 2);
    assert(eBj.total == 21 && eBj.isNaturalBlackjack && eBj.isSoft && !eBj.isBust);

    PlayingCard soft18[2] = { makeCard(12, 0), makeCard(5, 1) };
    auto eSoft = BlackjackEval::evaluate(soft18, 2);
    assert(eSoft.total == 18 && eSoft.isSoft && !eSoft.isBust && !eSoft.isNaturalBlackjack);

    PlayingCard hard18[3] = { makeCard(12, 0), makeCard(5, 1), makeCard(8, 2) };
    auto eHard = BlackjackEval::evaluate(hard18, 3);
    assert(eHard.total == 18 && !eHard.isSoft && !eHard.isBust);

    PlayingCard captured[2] = { makeCard(6, 3), makeCard(7, 2) };
    auto eHit21 = BlackjackEval::evaluateWithHit(captured, 2, makeCard(2, 1));
    assert(eHit21.total == 21 && !eHit21.isNaturalBlackjack && !eHit21.isBust);

    auto eBust = BlackjackEval::evaluateWithHit(captured, 2, makeCard(8, 0));
    assert(eBust.total == 27 && eBust.isBust);
}

/**
 * Verifies the exact RDR1 blackjack01 deterministic AI and full-table oracle across:
 * 1) Live-captured table where standing on 13 wins because Seat 1 doubles and Dealer busts;
 * 2) Pre-bet full-round prediction with an NPC acting before the human seat;
 * 3) Double Down 2x recommendation, Pair Split simulation, and Ace-upcard Insurance detection.
 */
static void testBlackjackOracleSimulator() {
    auto fillDeck = [](BlackjackSimInput& in, std::initializer_list<PlayingCard> prefix) {
        int idx = 0;
        for (const auto& c : prefix) {
            if (idx < 52) in.deck[idx++] = c;
        }
        while (idx < 52) {
            in.deck[idx++] = makeCard(0, 0);
        }
    };

    {
        BlackjackSimInput live{};
        live.gamePhase = 2;
        live.firstSeat = 0;
        live.curSeat = 0;
        live.humanSeat = 0;
        live.minBet = 2;
        live.deckNextIdx = 8;
        fillDeck(live, {
            makeCard(5, 0), makeCard(4, 0), makeCard(7, 3), makeCard(8, 1),
            makeCard(4, 1), makeCard(3, 0), makeCard(5, 2), makeCard(2, 0),
            makeCard(11, 3), makeCard(11, 0), makeCard(3, 1), makeCard(12, 2), makeCard(0, 3)
        });
        live.dealerNumCards = 2;
        live.dealerCards[0] = makeCard(8, 1);
        live.dealerCards[1] = makeCard(2, 0);

        for (int s = 0; s < 3; ++s) {
            live.seats[s].occupied = true;
            live.seats[s].participating = true;
            live.seats[s].chips = 260;
            live.seats[s].numActiveHands = 1;
            live.seats[s].curHandIdx = 0;
            live.seats[s].numCards[0] = 2;
            live.seats[s].bet[0] = 20;
        }
        live.seats[0].cards[0][0] = makeCard(5, 0);
        live.seats[0].cards[0][1] = makeCard(4, 1);
        live.seats[1].cards[0][0] = makeCard(4, 0);
        live.seats[1].cards[0][1] = makeCard(3, 0);
        live.seats[2].cards[0][0] = makeCard(7, 3);
        live.seats[2].cards[0][1] = makeCard(5, 2);

        auto orc = BlackjackEval::solveTable(live);
        assert(orc.valid);
        assert(orc.isHumanTurn);
        assert(orc.bestAction == BlackjackAction::Stand);
        assert(orc.bestOutcome == BlackjackOutcome::Win);
        assert(orc.bestNetHalfUnits == 2);
        assert(orc.bestDealerFinalTotal == 24 && orc.bestDealerBusts);
    }

    {
        BlackjackSimInput preBet{};
        preBet.gamePhase = 0;
        preBet.firstSeat = 0;
        preBet.curSeat = 0;
        preBet.humanSeat = 1;
        preBet.minBet = 2;
        preBet.deckNextIdx = 0;
        for (int s = 0; s < 2; ++s) {
            preBet.seats[s].occupied = true;
            preBet.seats[s].participating = true;
            preBet.seats[s].chips = 200;
        }
        fillDeck(preBet, {
            makeCard(4, 0), makeCard(3, 1), makeCard(8, 2),
            makeCard(2, 3), makeCard(4, 2), makeCard(6, 0),
            makeCard(8, 0), makeCard(8, 3), makeCard(7, 1)
        });

        auto orc = BlackjackEval::solveTable(preBet);
        assert(orc.valid && orc.isPreBet);
        assert(orc.previewHumanEval.total == 11);
        assert(orc.previewDealerEval.total == 18);
        assert(orc.yourTurnDeckIdx == 7);
        assert(orc.yourTurnNextCards[0].rank == 8);
        assert(orc.bestAction == BlackjackAction::Double);
        assert(orc.bestOutcome == BlackjackOutcome::Win);
        assert(orc.bestNetHalfUnits == 4);
        assert(orc.bestHumanNextTotal == 21);
        assert(orc.bestDealerFinalTotal == 18);
    }

    {
        BlackjackSimInput ins{};
        ins.gamePhase = 1;
        ins.firstSeat = 0;
        ins.curSeat = 0;
        ins.humanSeat = 0;
        ins.deckNextIdx = 4;
        ins.dealerNumCards = 2;
        ins.dealerCards[0] = makeCard(11, 0);
        ins.dealerCards[1] = makeCard(12, 3);
        ins.seats[0].occupied = true;
        ins.seats[0].participating = true;
        ins.seats[0].chips = 100;
        ins.seats[0].numActiveHands = 1;
        ins.seats[0].numCards[0] = 2;
        ins.seats[0].bet[0] = 10;
        ins.seats[0].cards[0][0] = makeCard(8, 0);
        ins.seats[0].cards[0][1] = makeCard(7, 1);
        fillDeck(ins, { makeCard(8, 0), makeCard(11, 0), makeCard(7, 1), makeCard(12, 3), makeCard(1, 0) });

        auto orc = BlackjackEval::solveTable(ins);
        assert(orc.valid && orc.isInsurance);
        assert(orc.dealerHasNaturalBlackjack);
        assert(!orc.humanHasNaturalBlackjack);
        assert(orc.bestOutcome == BlackjackOutcome::Lose);
    }

    {
        BlackjackSimInput sp{};
        sp.gamePhase = 2;
        sp.firstSeat = 0;
        sp.curSeat = 0;
        sp.humanSeat = 0;
        sp.deckNextIdx = 4;
        sp.dealerNumCards = 2;
        sp.dealerCards[0] = makeCard(8, 1);
        sp.dealerCards[1] = makeCard(7, 0);
        sp.seats[0].occupied = true;
        sp.seats[0].participating = true;
        sp.seats[0].chips = 100;
        sp.seats[0].numActiveHands = 1;
        sp.seats[0].numCards[0] = 2;
        sp.seats[0].bet[0] = 10;
        sp.seats[0].cards[0][0] = makeCard(12, 0);
        sp.seats[0].cards[0][1] = makeCard(12, 3);
        fillDeck(sp, {
            makeCard(12, 0), makeCard(8, 1), makeCard(12, 3), makeCard(7, 0),
            makeCard(10, 2), makeCard(11, 1)
        });

        auto orc = BlackjackEval::solveTable(sp);
        assert(orc.valid);
        assert(orc.bestAction == BlackjackAction::Split);
        assert(orc.bestOutcome == BlackjackOutcome::Win);
        assert(orc.bestNetHalfUnits == 4);
    }
}

/**
 * Verifies Liar's Dice table counting and Bluff, Exact (Spot On), and True bid verdicts.
 */
static void testLiarsDiceEvaluator() {
    int table[13] = { 6, 1, 3, 3, 4, 2, 4, 5, 4, 5, 5, 3, 2 };
    auto exact = LiarsDiceEval::evaluate(table, 13, 3, 4);
    assert(exact.totalDice == 13);
    assert(exact.faceCounts[4] == 3);
    assert(exact.faceCounts[5] == 3);
    assert(exact.faceCounts[3] == 3);
    assert(exact.bidActualCount == 3);
    assert(exact.verdict == BidVerdict::Exact);

    auto bluff = LiarsDiceEval::evaluate(table, 13, 4, 4);
    assert(bluff.verdict == BidVerdict::Bluff);

    auto trueBid = LiarsDiceEval::evaluate(table, 13, 2, 4);
    assert(trueBid.verdict == BidVerdict::True);

    auto noBid = LiarsDiceEval::evaluate(table, 13, 0, 0);
    assert(noBid.verdict == BidVerdict::None && noBid.bestFaceCount == 3);
}

/**
 * Verifies Five Finger Fillet sequence queue wrapping, timer normalization, and cadence bounds.
 */
static void testFiveFingerFilletEvaluator() {
    FilletState st;
    st.active = true;
    st.playerTurn = true;
    st.roundActive = true;
    st.totalLaps = 2;
    st.currentLap = 0;
    st.currentStep = 2;
    st.timeRemainingSec = 10.0f;
    st.timeLimitSec = 20.0f;
    st.sequence = {
        FilletButton::Key1,
        FilletButton::Key2,
        FilletButton::Key1,
        FilletButton::Key3
    };

    assert(FilletEval::mapScriptCode(0) == FilletButton::Key1);
    assert(FilletEval::mapScriptCode(3) == FilletButton::Key2);
    assert(FilletEval::mapScriptCode(2) == FilletButton::Key3);
    assert(FilletEval::mapScriptCode(1) == FilletButton::Key4);

    auto q = FilletEval::buildUpcomingQueue(st, 6);
    assert(q.size() == 6);
    assert(q[0] == FilletButton::Key1);
    assert(q[1] == FilletButton::Key3);
    assert(q[2] == FilletButton::Key1);
    assert(q[3] == FilletButton::Key2);
    assert(q[4] == FilletButton::Key1);
    assert(q[5] == FilletButton::Key3);

    float tn = FilletEval::normalizedTimeRemaining(st);
    assert(tn > 0.49f && tn < 0.51f);

    st.roundNumber = 1;
    uint64_t delay = FilletEval::recommendedAutoPressDelayMs(st);
    assert(delay == 250);

    st.roundNumber = 3;
    assert(FilletEval::recommendedAutoPressDelayMs(st) == 225);

    FilletState lastStep = st;
    lastStep.currentStep = static_cast<int>(st.sequence.size());
    uint64_t lastDelay = FilletEval::recommendedAutoPressDelayMs(lastStep);
    assert(lastDelay == 235);
}

/**
 * Verifies Horseshoes stake alignment classification and Ringer Auto-Release crossing detection.
 */
static void testHorseshoesEvaluator() {
    assert(HorseshoesEval::classifyAim(0.0f, 1.25f) == HorseshoeAimStatus::Aligned);
    assert(HorseshoesEval::classifyAim(-3.5f, 1.25f) == HorseshoeAimStatus::AimRight);
    assert(HorseshoesEval::classifyAim(4.0f, 1.25f) == HorseshoeAimStatus::AimLeft);

    assert(HorseshoesEval::classifyPower(false, 0.69f, 0.0f, 0.64f, 0.74f) == HorseshoePowerStatus::Idle);
    assert(HorseshoesEval::classifyPower(true, 0.69f, 1.2f, 0.64f, 0.74f) == HorseshoePowerStatus::BuildSwing);
    assert(HorseshoesEval::classifyPower(true, 0.45f, 3.0f, 0.64f, 0.74f) == HorseshoePowerStatus::Short);
    assert(HorseshoesEval::classifyPower(true, 0.69f, 3.0f, 0.64f, 0.74f) == HorseshoePowerStatus::Ringer);
    assert(HorseshoesEval::classifyPower(true, 0.85f, 3.0f, 0.64f, 0.74f) == HorseshoePowerStatus::Long);

    float ideal11 = HorseshoesEval::solveIdealRingerPower(11.60f, 3.10f);
    assert(ideal11 > 0.670f && ideal11 < 0.682f);
    float idealFar = HorseshoesEval::solveIdealRingerPower(12.20f, 3.10f);
    assert(idealFar > ideal11);

    assert(!HorseshoesEval::shouldTriggerAutoRelease(true, true, true, 0.70f, 0.60f, -1.5f, 11.60f, 0.72f));
    assert(!HorseshoesEval::shouldTriggerAutoRelease(true, true, false, 0.61f, 0.65f, 3.10f, 11.60f, 0.72f));
    assert(!HorseshoesEval::shouldTriggerAutoRelease(true, true, true, 0.61f, 0.65f, 1.5f, 11.60f, 0.72f));
    assert(HorseshoesEval::shouldTriggerAutoRelease(true, true, true, 0.61f, 0.65f, 3.10f, 11.60f, 0.72f));
    assert(!HorseshoesEval::shouldTriggerAutoRelease(true, true, true, 0.20f, 0.30f, 3.10f, 11.60f, 0.72f));
}

/**
 * Verifies RdrInput gamepad bitmask mapping and keyboard/mouse/gamepad badge formatting.
 */
static void testRdrInputFormatting() {
    assert(RdrInputFormat::padCodeToIoPadMask(0x00) == 0x00000040u);
    assert(RdrInputFormat::padCodeToIoPadMask(0x01) == 0x00000020u);
    assert(RdrInputFormat::padCodeToIoPadMask(0x03) == 0x00000010u);
    assert(RdrInputFormat::padCodeToIoPadMask(0x02) == 0x00000080u);
    assert(RdrInputFormat::padCodeToIoPadMask(0x11) == 0x00000002u);
    assert(RdrInputFormat::padCodeToAnalogOffset(0x11) == 0x1Eu);
    assert(RdrInputFormat::padCodeToAnalogOffset(0x00) == 0u);

    assert(RdrInputFormat::formatGamepadCode(0x00) == L"A");
    assert(RdrInputFormat::formatGamepadCode(0x01) == L"B");
    assert(RdrInputFormat::formatGamepadCode(0x03) == L"X");
    assert(RdrInputFormat::formatGamepadCode(0x02) == L"Y");
    assert(RdrInputFormat::formatGamepadCode(0x11) == L"RT");

    assert(RdrInputFormat::formatKeyboardMouseCode(2, 0x39) == L"SPC");
    assert(RdrInputFormat::formatKeyboardMouseCode(2, 0x4F) == L"N1");
    assert(RdrInputFormat::formatKeyboardMouseCode(3, 0) == L"LMB");
    assert(RdrInputFormat::formatKeyboardMouseCode(3, 1) == L"RMB");
    assert(std::string(RdrInputFormat::actionName(GameAction::HorseshoesRelease)) == "@HORSESHOES.RELEASE");
    assert(std::string(RdrInputFormat::actionName(GameAction::FilletButtonA)) == "@FIVE_FINGER.A_BUTTON");
    assert(std::string(RdrInputFormat::actionName(GameAction::ArmWrestlingWrestle)) == "@ARM_WRESTLING.WRESTLE");
    assert(std::string(RdrInputFormat::actionName(GameAction::ArmWrestlingSlam)) == "@ARM_WRESTLING.SLAM");
}

/**
 * Verifies Arm Wrestling tactical classification and push/hold/slam cadence logic.
 */
static void testArmWrestlingEvaluator() {
    ArmWrestlingState st;
    st.active = true;
    st.matchLive = false;
    assert(ArmWrestlingEval::classifyTactic(st) == ArmWrestlingTactic::Waiting);

    st.matchLive = true;
    st.armProgress = 0.0f;
    st.playerStamina = 0.70f;
    st.opponentPushing = true;
    assert(ArmWrestlingEval::classifyTactic(st) == ArmWrestlingTactic::HoldDefend);

    st.opponentPushing = false;
    assert(ArmWrestlingEval::classifyTactic(st) == ArmWrestlingTactic::PushNow);
    assert(ArmWrestlingEval::recommendedMashIntervalMs(st) == 65);

    st.playerStamina = 0.15f;
    assert(ArmWrestlingEval::updateRechargeLatch(false, st.playerStamina));
    assert(ArmWrestlingEval::updateRechargeLatch(true, 0.50f));
    assert(!ArmWrestlingEval::updateRechargeLatch(true, 0.85f));
    st.rechargingStamina = true;
    assert(ArmWrestlingEval::classifyTactic(st) == ArmWrestlingTactic::HoldDefend);

    st.rechargingStamina = false;
    st.playerStamina = 0.50f;
    st.armProgress = 0.85f;
    assert(ArmWrestlingEval::classifyTactic(st) == ArmWrestlingTactic::SlamFinish);
    assert(ArmWrestlingEval::recommendedMashIntervalMs(st) == 55);

    float normMid = ArmWrestlingEval::armProgressToMeterNorm(0.0f);
    assert(normMid > 0.49f && normMid < 0.51f);
}

/**
 * Verifies Poker remaining-deck shuffling preserves dealt cards and all 52 unique cards.
 */
static void testPokerDeckShuffle() {
    int32_t deck[104] = {};
    int idx = 0;
    for (int s = 0; s < 4; ++s) {
        for (int r = 0; r < 13; ++r) {
            deck[2 * idx]     = r;
            deck[2 * idx + 1] = s;
            idx++;
        }
    }

    int32_t before[104];
    std::memcpy(before, deck, sizeof(deck));

    assert(PokerEval::shuffleRemainingDeck(deck, 14, 0x123456789ABCDEF0ULL));
    for (int i = 0; i < 14; ++i) {
        assert(deck[2 * i] == before[2 * i]);
        assert(deck[2 * i + 1] == before[2 * i + 1]);
    }

    bool seen[52] = {};
    int diffCount = 0;
    for (int i = 0; i < 52; ++i) {
        int r = deck[2 * i];
        int s = deck[2 * i + 1];
        assert(r >= 0 && r < 13 && s >= 0 && s < 4);
        int id = s * 13 + r;
        assert(!seen[id]);
        seen[id] = true;
        if (i >= 14 && (r != before[2 * i] || s != before[2 * i + 1])) {
            diffCount++;
        }
    }
    assert(diffCount > 10);
    assert(!PokerEval::shuffleRemainingDeck(deck, 51, 42ULL));
    assert(!PokerEval::shuffleRemainingDeck(deck, -1, 42ULL));
}

/**
 * Runs all PokerEval, BlackjackEval, LiarsDiceEval, FilletEval, HorseshoesEval, ArmWrestlingEval, RdrInput, I18n, and Theme unit tests.
 */
int main() {
    testRoyalVsStraightFlush();
    testWheelVsSixHighStraight();
    testFullHouseFromTwoTrips();
    testCapturedTurnThreeOfAKind();
    testCapturedFlopPocketPair();
    testPreFlopTwoCardOrdering();
    testSplitPotExactTie();
    testPokerDeckShuffle();
    testBlackjackEvaluator();
    testBlackjackOracleSimulator();
    testLiarsDiceEvaluator();
    testFiveFingerFilletEvaluator();
    testHorseshoesEvaluator();
    testArmWrestlingEvaluator();
    testRdrInputFormatting();
    testI18nJsonLoader();
    testThemeJsonLoader();
    std::cout << "All 17 Easy Gambling unit test suites PASSED!" << std::endl;
    return 0;
}
