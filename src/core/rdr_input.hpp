#pragma once

#include <atomic>
#include <cstdint>
#include <string>

/**
 * Logical RDR1 minigame actions queried for live keybind labels and native input injection.
 */
enum class GameAction : uint8_t {
    FilletButtonA = 0,
    FilletButtonB = 1,
    FilletButtonC = 2,
    FilletButtonD = 3,
    HorseshoesRelease = 4,
    ArmWrestlingWrestle = 5,
    ArmWrestlingSlam = 6,
    Count = 7
};

/**
 * Snapshot of a single RDR1 game action's resolved runtime ID and active bindings.
 */
struct ActionBindingInfo {
    int32_t actionId = -1;
    int32_t padDevice = -1;
    int32_t padCode = -1;
    int32_t kbDevice = -1;
    int32_t kbCode = -1;
    uint32_t ioPadMask = 0;
    uint8_t analogOffset = 0;
    std::wstring kbLabel;
    std::wstring padLabel;
};

/**
 * Pure formatting and mapping helpers for RDR1 DirectInput scancodes, mouse buttons,
 * and gamepad codes (unit-tested independently of RDR.exe).
 */
namespace RdrInputFormat {

/**
 * Maps an RDR1 logical gamepad button code to its rage::ioPad 32-bit button bitmask.
 */
uint32_t padCodeToIoPadMask(int32_t padCode);

/**
 * Maps an RDR1 logical gamepad button code to its optional rage::ioPad analog pressure byte offset.
 */
uint8_t padCodeToAnalogOffset(int32_t padCode);

/**
 * Formats an RDR1 gamepad button code into a short badge label (e.g. A, B, X, Y, RT).
 */
std::wstring formatGamepadCode(int32_t padCode);

/**
 * Formats an RDR1 keyboard/mouse binding pair (deviceType, code) into a short badge label
 * (e.g. 1, E, SPC, LMB, RMB, MB4), supporting DirectInput scancodes and mouse buttons.
 */
std::wstring formatKeyboardMouseCode(int32_t deviceType, int32_t code);

/**
 * Returns the canonical RDR1 action name string for the given GameAction.
 */
const char* actionName(GameAction action);

}

/**
 * Native RDR1 PC input reader and device-agnostic action injector.
 *
 * Locates RDR1's g_InputMgr, its 4-slot post-input frame callback array, and getPadManager
 * via unique .text AOB signatures (no hardcoded RVAs, no code patching). Reads live user
 * keybindings and active Keyboard/Mouse vs Gamepad mode for overlay display, and injects
 * full 3-frame Pressed -> Held -> Released pulses directly into ActionStateMgr and ioPad
 * on the game thread so assists work identically with custom keybinds and controllers.
 */
class RdrInput {
public:
    RdrInput() = default;
    ~RdrInput();

    RdrInput(const RdrInput&) = delete;
    RdrInput& operator=(const RdrInput&) = delete;

    /**
     * Scans RDR.exe .text for g_InputMgr, post-input callback slots, and getPadManager,
     * registers the post-input callback, and reads initial bindings.
     */
    bool init();

    /**
     * Unregisters the post-input callback cleanly before DLL unload.
     */
    void shutdown();

    /**
     * Returns true if the native post-input frame callback is installed and active.
     */
    bool isNativeInjectionReady() const { return m_callbackSlot != nullptr; }

    /**
     * Returns true when RDR1 reports Keyboard/Mouse as the active input device.
     */
    bool isUsingKeyboardMouse() const { return m_usingKeyboardMouse.load(std::memory_order_relaxed); }

    /**
     * Refreshes active device mode and live action bindings from g_InputMgr (throttled internally).
     */
    void refreshBindingsIfDue(bool force = false);

    /**
     * Returns the current user-facing badge label for action matching the active input device
     * (live bound PC key/mouse button on KB+M, or gamepad button name on controller).
     */
    std::wstring displayLabel(GameAction action) const;

    /**
     * Triggers a device-agnostic single press of action. Uses native RAGE ActionState + ioPad
     * injection when ready, falling back to SendInput using the live-read PC binding otherwise.
     */
    bool triggerAction(GameAction action);

    /**
     * Enables or disables continuous native holding of action on every game frame
     * (used for Arm Wrestling defend/hold posture).
     */
    void setHeldAction(GameAction action, bool held);

    /**
     * Clears any continuously held native action immediately.
     */
    void clearHeldAction();

    /**
     * Releases any pending fallback SendInput key if native injection was unavailable.
     */
    void tickFallbackRelease();

private:
    static void __cdecl postInputCallback();
    void applyPendingPulseOnGameThread();
    bool sendFallbackEvent(GameAction action, bool keyDown);

    uintptr_t m_inputMgrPtrAddr = 0;
    uintptr_t m_getPadMgrFnAddr = 0;
    void** m_callbackSlot = nullptr;

    std::atomic<bool> m_usingKeyboardMouse{ true };
    std::atomic<uint64_t> m_pendingPulse{ 0 };
    std::atomic<uint64_t> m_heldAction{ 0 };
    uint64_t m_lastRefreshMs = 0;

    ActionBindingInfo m_bindings[static_cast<size_t>(GameAction::Count)]{};

    bool m_fallbackHeld = false;
    GameAction m_fallbackAction = GameAction::FilletButtonA;
    uint64_t m_fallbackDownMs = 0;
};
