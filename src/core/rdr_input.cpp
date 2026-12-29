#include "core/rdr_input.hpp"

#include <windows.h>
#include <algorithm>
#include <cstring>

namespace {

constexpr size_t kActionCount = static_cast<size_t>(GameAction::Count);

constexpr size_t kInputMgrOffActionStateMgr = 0x00;
constexpr size_t kInputMgrOffActiveMapHead  = 0x98;
constexpr size_t kInputMgrOffDisplayMapHead = 0xE8;

constexpr size_t kAsmOffBucketsPtr  = 0x00;
constexpr size_t kAsmOffBucketCount = 0x08;
constexpr size_t kAsmOffBucketCap   = 0x0C;
constexpr size_t kAsmOffKbFlagA     = 0x34;
constexpr size_t kAsmOffKbFlagB     = 0x35;

constexpr size_t kPadOffDownButtons     = 0x0C;
constexpr size_t kPadOffPressedButtons  = 0x10;
constexpr size_t kPadOffReleasedButtons = 0x14;

constexpr uint32_t kActionFlagDown     = 0x001u;
constexpr uint32_t kActionFlagPressed  = 0x008u;
constexpr uint32_t kActionFlagReleased = 0x010u;
constexpr uint32_t kActionFlagSuppress = 0x400u;
constexpr uint32_t kActionFlagCleanup  = 0x219u;

struct ActionStateBucket {
    uint32_t actionId;
    uint32_t stateFlags;
    uint32_t hash;
};

struct TextSlice {
    const uint8_t* start = nullptr;
    size_t size = 0;
};

std::atomic<RdrInput*> g_activeInputInstance{ nullptr };

TextSlice getMainTextSection() {
    TextSlice res;
    HMODULE hMod = GetModuleHandleW(nullptr);
    if (!hMod) return res;
    auto* base = reinterpret_cast<const uint8_t*>(hMod);
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return res;
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return res;

    auto* sec = IMAGE_FIRST_SECTION(nt);
    for (WORD s = 0; s < nt->FileHeader.NumberOfSections; ++s) {
        if (std::memcmp(sec[s].Name, ".text", 5) == 0) {
            res.start = base + sec[s].VirtualAddress;
            res.size = sec[s].Misc.VirtualSize;
            return res;
        }
    }
    return res;
}

uintptr_t resolveRipRel32(const uint8_t* dispPtr) {
    int32_t disp = 0;
    std::memcpy(&disp, dispPtr, sizeof(disp));
    uintptr_t nextRip = reinterpret_cast<uintptr_t>(dispPtr + 4);
    return static_cast<uintptr_t>(static_cast<intptr_t>(nextRip) + disp);
}

bool findPostInputHookTargets(const TextSlice& text, uintptr_t& outInputMgrPtr, uintptr_t& outCallbacksArray) {
    if (!text.start || text.size < 40) return false;
    for (size_t i = 0; i + 39 <= text.size; ++i) {
        const uint8_t* p = text.start + i;
        if (p[0] == 0x48 && p[1] == 0x8B && p[2] == 0x0D &&
            p[7] == 0xE8 &&
            p[12] == 0x48 && p[13] == 0x8D && p[14] == 0x1D &&
            p[19] == 0xBF && p[20] == 0x04 && p[21] == 0x00 && p[22] == 0x00 && p[23] == 0x00 &&
            p[24] == 0x66 && p[25] == 0x0F && p[26] == 0x1F && p[27] == 0x44 && p[28] == 0x00 && p[29] == 0x00 &&
            p[30] == 0x48 && p[31] == 0x8B && p[32] == 0x03 &&
            p[33] == 0x48 && p[34] == 0x85 && p[35] == 0xC0 &&
            p[36] == 0x74 && p[37] == 0x02 && p[38] == 0xFF) {
            outInputMgrPtr = resolveRipRel32(p + 3);
            outCallbacksArray = resolveRipRel32(p + 15);
            return true;
        }
    }
    return false;
}

uintptr_t findGetPadManagerFn(const TextSlice& text) {
    if (!text.start || text.size < 24) return 0;
    for (size_t i = 0; i + 21 <= text.size; ++i) {
        const uint8_t* p = text.start + i;
        if (p[0] == 0x85 && p[1] == 0xF6 && p[2] == 0x78 && p[3] == 0x2D &&
            p[4] == 0xE8 &&
            p[9] == 0x48 && p[10] == 0x8B && p[11] == 0x00 &&
            p[12] == 0x48 && p[13] == 0x8B && p[14] == 0x14 && p[15] == 0xF0 &&
            p[16] == 0x8B && p[17] == 0x42 && p[18] == 0x10 &&
            p[19] == 0x0F && p[20] == 0xA3) {
            return resolveRipRel32(p + 5);
        }
    }
    return 0;
}

uint64_t packPulse(uint32_t actionId, uint32_t ioPadMask, uint8_t analogOffset, uint8_t framesLeft) {
    return (static_cast<uint64_t>(actionId & 0xFFFu))
         | (static_cast<uint64_t>(ioPadMask) << 12)
         | (static_cast<uint64_t>(analogOffset) << 44)
         | (static_cast<uint64_t>(framesLeft & 0xFu) << 52);
}

void unpackPulse(uint64_t packed, uint32_t& actionId, uint32_t& ioPadMask, uint8_t& analogOffset, uint8_t& framesLeft) {
    actionId = static_cast<uint32_t>(packed & 0xFFFu);
    ioPadMask = static_cast<uint32_t>((packed >> 12) & 0xFFFFFFFFULL);
    analogOffset = static_cast<uint8_t>((packed >> 44) & 0xFFu);
    framesLeft = static_cast<uint8_t>((packed >> 52) & 0xFu);
}

struct RawBindingEntry {
    int32_t actionId = -1;
    int32_t padDevice = -1;
    int32_t padCode = -1;
    int32_t kbDevice = -1;
    int32_t kbCode = -1;
};

bool readMsvcStdString(uintptr_t strAddr, char* outBuf, size_t outCap) {
    if (strAddr < 0x10000 || outCap < 2) return false;
    uint64_t len = *reinterpret_cast<const uint64_t*>(strAddr + 16);
    uint64_t cap = *reinterpret_cast<const uint64_t*>(strAddr + 24);
    if (len == 0 || len >= outCap || cap < len || cap > 4096) return false;
    const char* src = (cap >= 16)
        ? *reinterpret_cast<const char* const*>(strAddr)
        : reinterpret_cast<const char*>(strAddr);
    if (reinterpret_cast<uintptr_t>(src) < 0x10000) return false;
    std::memcpy(outBuf, src, static_cast<size_t>(len));
    outBuf[len] = '\0';
    return true;
}

int matchTrackedActionName(const char* name) {
    for (size_t i = 0; i < kActionCount; ++i) {
        if (std::strcmp(name, RdrInputFormat::actionName(static_cast<GameAction>(i))) == 0) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool safeReadInputStateAndBindings(
    uintptr_t inputMgrPtrAddr,
    bool& outUsingKbMouse,
    RawBindingEntry outEntries[kActionCount])
{
    __try {
        if (!inputMgrPtrAddr) return false;
        uintptr_t inputMgr = *reinterpret_cast<const uintptr_t*>(inputMgrPtrAddr);
        if (inputMgr < 0x10000) return false;

        uintptr_t asmPtr = *reinterpret_cast<const uintptr_t*>(inputMgr + kInputMgrOffActionStateMgr);
        if (asmPtr >= 0x10000) {
            uint8_t kbA = *reinterpret_cast<const uint8_t*>(asmPtr + kAsmOffKbFlagA);
            uint8_t kbB = *reinterpret_cast<const uint8_t*>(asmPtr + kAsmOffKbFlagB);
            outUsingKbMouse = (kbA != 0 || kbB != 0);
        }

        auto walkMap = [&](size_t mapOffset, bool recordActionId) {
            uintptr_t head = *reinterpret_cast<const uintptr_t*>(inputMgr + mapOffset);
            uint64_t mapSize = *reinterpret_cast<const uint64_t*>(inputMgr + mapOffset + 8);
            if (head < 0x10000 || mapSize == 0 || mapSize > 512) return;

            uintptr_t node = *reinterpret_cast<const uintptr_t*>(head);
            int32_t rank = 0;
            for (uint64_t step = 0; step < mapSize + 4 && node >= 0x10000 && node != head; ++step) {
                uint8_t isNil = *reinterpret_cast<const uint8_t*>(node + 0x19);
                if (isNil != 0) break;

                char keyBuf[96] = {};
                if (readMsvcStdString(node + 0x20, keyBuf, sizeof(keyBuf))) {
                    int idx = matchTrackedActionName(keyBuf);
                    if (idx >= 0) {
                        if (recordActionId) {
                            outEntries[idx].actionId = rank;
                        }
                        int32_t pd = *reinterpret_cast<const int32_t*>(node + 0x70);
                        int32_t pc = *reinterpret_cast<const int32_t*>(node + 0x74);
                        int32_t kd = *reinterpret_cast<const int32_t*>(node + 0x80);
                        int32_t kc = *reinterpret_cast<const int32_t*>(node + 0x84);
                        if (pd >= 0) {
                            outEntries[idx].padDevice = pd;
                            outEntries[idx].padCode = pc;
                        }
                        if (kd >= 0) {
                            outEntries[idx].kbDevice = kd;
                            outEntries[idx].kbCode = kc;
                        }
                    }
                }

                uintptr_t right = *reinterpret_cast<const uintptr_t*>(node + 0x10);
                if (right >= 0x10000 && *reinterpret_cast<const uint8_t*>(right + 0x19) == 0) {
                    node = right;
                    for (int guard = 0; guard < 64; ++guard) {
                        uintptr_t left = *reinterpret_cast<const uintptr_t*>(node);
                        if (left < 0x10000 || *reinterpret_cast<const uint8_t*>(left + 0x19) != 0) break;
                        node = left;
                    }
                } else {
                    uintptr_t parent = *reinterpret_cast<const uintptr_t*>(node + 0x08);
                    for (int guard = 0; guard < 64 && parent >= 0x10000; ++guard) {
                        if (*reinterpret_cast<const uint8_t*>(parent + 0x19) != 0) break;
                        if (node != *reinterpret_cast<const uintptr_t*>(parent + 0x10)) break;
                        node = parent;
                        parent = *reinterpret_cast<const uintptr_t*>(node + 0x08);
                    }
                    node = parent;
                }
                ++rank;
            }
        };

        walkMap(kInputMgrOffActiveMapHead, true);
        walkMap(kInputMgrOffDisplayMapHead, false);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void safeInjectNativePulse(
    uintptr_t inputMgrPtrAddr,
    uintptr_t getPadMgrFnAddr,
    uint32_t actionId,
    uint32_t ioPadMask,
    uint8_t analogOffset,
    uint8_t framesLeft)
{
    __try {
        if (inputMgrPtrAddr != 0) {
            uintptr_t inputMgr = *reinterpret_cast<const uintptr_t*>(inputMgrPtrAddr);
            uintptr_t asmPtr = (inputMgr >= 0x10000)
                ? *reinterpret_cast<const uintptr_t*>(inputMgr + kInputMgrOffActionStateMgr)
                : 0;
            if (asmPtr >= 0x10000) {
                uintptr_t bucketsAddr = *reinterpret_cast<const uintptr_t*>(asmPtr + kAsmOffBucketsPtr);
                uint32_t count = *reinterpret_cast<const uint32_t*>(asmPtr + kAsmOffBucketCount);
                uint32_t cap = *reinterpret_cast<const uint32_t*>(asmPtr + kAsmOffBucketCap);
                if (bucketsAddr >= 0x10000 && count > 0 && cap >= 8 && cap <= 4096 && (cap & (cap - 1u)) == 0) {
                    auto* buckets = reinterpret_cast<ActionStateBucket*>(bucketsAddr);
                    uint32_t targetHash = actionId & 0xFFFFFFFDu;
                    uint32_t mask = cap - 1u;
                    uint32_t idx = targetHash & mask;
                    uint32_t probe = 0;
                    for (uint32_t step = 0; step < cap; ++step) {
                        ActionStateBucket& b = buckets[idx];
                        if (b.hash == 0xFFFFFFFFu) break;
                        if (b.hash == targetHash && b.actionId == actionId) {
                            if (framesLeft == 4) {
                                b.stateFlags = (b.stateFlags & ~kActionFlagSuppress) | kActionFlagDown;
                            } else if (framesLeft == 3) {
                                b.stateFlags = (b.stateFlags & ~kActionFlagSuppress) | kActionFlagDown | kActionFlagPressed;
                            } else if (framesLeft == 2) {
                                b.stateFlags = (b.stateFlags & ~(kActionFlagDown | kActionFlagPressed | kActionFlagSuppress)) | kActionFlagReleased;
                            } else if (framesLeft == 1) {
                                b.stateFlags &= ~kActionFlagCleanup;
                            }
                            break;
                        }
                        ++probe;
                        idx = (idx + probe) & mask;
                    }
                }
            }
        }

        if (getPadMgrFnAddr != 0 && ioPadMask != 0) {
            using GetPadMgrFn = uintptr_t* (__fastcall*)();
            auto fn = reinterpret_cast<GetPadMgrFn>(getPadMgrFnAddr);
            uintptr_t* padMgr = fn();
            if (reinterpret_cast<uintptr_t>(padMgr) >= 0x10000) {
                uintptr_t padArr = *padMgr;
                if (padArr >= 0x10000) {
                    uintptr_t pad0 = *reinterpret_cast<const uintptr_t*>(padArr);
                    if (pad0 >= 0x10000) {
                        if (framesLeft == 4) {
                            *reinterpret_cast<uint32_t*>(pad0 + kPadOffDownButtons) |= ioPadMask;
                            if (analogOffset != 0) {
                                *reinterpret_cast<uint8_t*>(pad0 + analogOffset) = 0xFFu;
                            }
                        } else if (framesLeft == 3) {
                            *reinterpret_cast<uint32_t*>(pad0 + kPadOffDownButtons) |= ioPadMask;
                            *reinterpret_cast<uint32_t*>(pad0 + kPadOffPressedButtons) |= ioPadMask;
                            if (analogOffset != 0) {
                                *reinterpret_cast<uint8_t*>(pad0 + analogOffset) = 0xFFu;
                            }
                        } else if (framesLeft == 2) {
                            *reinterpret_cast<uint32_t*>(pad0 + kPadOffReleasedButtons) |= ioPadMask;
                        }
                    }
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

void initDefaultBindings(ActionBindingInfo bindings[kActionCount]) {
    const int32_t defPad[kActionCount] = { 0x00, 0x01, 0x03, 0x02, 0x11, 0x00, 0x02 };
    const int32_t defKb[kActionCount]  = { 0x02, 0x03, 0x04, 0x05, 0x39, 0x39, 0x1F };
    for (size_t i = 0; i < kActionCount; ++i) {
        bindings[i].actionId = -1;
        bindings[i].padDevice = 0;
        bindings[i].padCode = defPad[i];
        bindings[i].kbDevice = 2;
        bindings[i].kbCode = defKb[i];
        bindings[i].ioPadMask = RdrInputFormat::padCodeToIoPadMask(defPad[i]);
        bindings[i].analogOffset = RdrInputFormat::padCodeToAnalogOffset(defPad[i]);
        bindings[i].kbLabel = RdrInputFormat::formatKeyboardMouseCode(2, defKb[i]);
        bindings[i].padLabel = RdrInputFormat::formatGamepadCode(defPad[i]);
    }
}

}

namespace RdrInputFormat {

const char* actionName(GameAction action) {
    switch (action) {
        case GameAction::FilletButtonA:     return "@FIVE_FINGER.A_BUTTON";
        case GameAction::FilletButtonB:     return "@FIVE_FINGER.B_BUTTON";
        case GameAction::FilletButtonC:     return "@FIVE_FINGER.C_BUTTON";
        case GameAction::FilletButtonD:     return "@FIVE_FINGER.D_BUTTON";
        case GameAction::HorseshoesRelease:   return "@HORSESHOES.RELEASE";
        case GameAction::ArmWrestlingWrestle: return "@ARM_WRESTLING.WRESTLE";
        case GameAction::ArmWrestlingSlam:    return "@ARM_WRESTLING.SLAM";
        default:                              return "";
    }
}

uint32_t padCodeToIoPadMask(int32_t padCode) {
    switch (padCode) {
        case 0x00: return 0x00000040u;
        case 0x01: return 0x00000020u;
        case 0x02: return 0x00000080u;
        case 0x03: return 0x00000010u;
        case 0x08: return 0x00008000u;
        case 0x09: return 0x00002000u;
        case 0x0A: return 0x00001000u;
        case 0x0B: return 0x00004000u;
        case 0x0C: return 0x00000800u;
        case 0x0D: return 0x00000100u;
        case 0x0E: return 0x00000004u;
        case 0x0F: return 0x00000008u;
        case 0x10: return 0x00000001u;
        case 0x11: return 0x00000002u;
        case 0x12: return 0x00000200u;
        case 0x13: return 0x00000400u;
        default:   return 0u;
    }
}

uint8_t padCodeToAnalogOffset(int32_t padCode) {
    switch (padCode) {
        case 0x10: return 0x1Du;
        case 0x11: return 0x1Eu;
        case 0x0E: return 0x1Fu;
        case 0x0F: return 0x20u;
        default:   return 0u;
    }
}

std::wstring formatGamepadCode(int32_t padCode) {
    switch (padCode) {
        case 0x00: return L"A";
        case 0x01: return L"B";
        case 0x02: return L"Y";
        case 0x03: return L"X";
        case 0x08: return L"UP";
        case 0x09: return L"DN";
        case 0x0A: return L"LEFT";
        case 0x0B: return L"RGHT";
        case 0x0C: return L"STRT";
        case 0x0D: return L"BACK";
        case 0x0E: return L"LB";
        case 0x0F: return L"RB";
        case 0x10: return L"LT";
        case 0x11: return L"RT";
        case 0x12: return L"LS";
        case 0x13: return L"RS";
        default:   return L"?";
    }
}

std::wstring formatKeyboardMouseCode(int32_t deviceType, int32_t code) {
    if (deviceType == 3) {
        switch (code) {
            case 0: return L"LMB";
            case 1: return L"RMB";
            case 2: return L"MMB";
            case 3: return L"MB4";
            case 4: return L"MB5";
            default: return L"MS";
        }
    }
    if (deviceType != 2 || code <= 0 || code > 0xFF) {
        return L"?";
    }

    switch (code) {
        case 0x01: return L"ESC";
        case 0x0E: return L"BKSP";
        case 0x0F: return L"TAB";
        case 0x1C: return L"ENT";
        case 0x1D: return L"LCTL";
        case 0x2A: return L"SHFT";
        case 0x36: return L"RSHF";
        case 0x38: return L"ALT";
        case 0x39: return L"SPC";
        case 0x4F: return L"N1";
        case 0x50: return L"N2";
        case 0x51: return L"N3";
        case 0x4B: return L"N4";
        case 0x4C: return L"N5";
        case 0x4D: return L"N6";
        case 0x47: return L"N7";
        case 0x48: return L"N8";
        case 0x49: return L"N9";
        case 0x52: return L"N0";
        case 0xC8: return L"\u2191";
        case 0xD0: return L"\u2193";
        case 0xCB: return L"\u2190";
        case 0xCD: return L"\u2192";
        default: break;
    }

    bool extended = (code & 0x80) != 0;
    LONG lparam = (static_cast<LONG>(code & 0x7F) << 16) | (extended ? (1L << 24) : 0L);
    wchar_t buf[32] = {};
    int len = GetKeyNameTextW(lparam, buf, 32);
    if (len > 0) {
        std::wstring s(buf, static_cast<size_t>(len));
        if (s.size() > 4) {
            s.resize(4);
        }
        return s;
    }
    return L"?";
}

}

RdrInput::~RdrInput() {
    shutdown();
}

bool RdrInput::init() {
    initDefaultBindings(m_bindings);

    TextSlice text = getMainTextSection();
    if (!text.start || text.size == 0) return false;

    uintptr_t callbacksAddr = 0;
    if (!findPostInputHookTargets(text, m_inputMgrPtrAddr, callbacksAddr)) {
        return false;
    }

    m_getPadMgrFnAddr = findGetPadManagerFn(text);
    refreshBindingsIfDue(true);

    g_activeInputInstance.store(this, std::memory_order_release);
    auto* slots = reinterpret_cast<void**>(callbacksAddr);
    void* fnPtr = reinterpret_cast<void*>(&RdrInput::postInputCallback);
    for (int i = 0; i < 4; ++i) {
        if (InterlockedCompareExchangePointer(&slots[i], fnPtr, nullptr) == nullptr) {
            m_callbackSlot = &slots[i];
            break;
        }
    }

    return m_inputMgrPtrAddr != 0;
}

void RdrInput::shutdown() {
    m_pendingPulse.store(0, std::memory_order_release);
    m_heldAction.store(0, std::memory_order_release);
    if (m_callbackSlot != nullptr) {
        void* fnPtr = reinterpret_cast<void*>(&RdrInput::postInputCallback);
        InterlockedCompareExchangePointer(m_callbackSlot, nullptr, fnPtr);
        m_callbackSlot = nullptr;
        g_activeInputInstance.store(nullptr, std::memory_order_release);
        Sleep(25);
    } else {
        g_activeInputInstance.store(nullptr, std::memory_order_release);
    }

    if (m_fallbackHeld) {
        sendFallbackEvent(m_fallbackAction, false);
        m_fallbackHeld = false;
    }
}

void RdrInput::refreshBindingsIfDue(bool force) {
    uint64_t now = GetTickCount64();
    if (!force && (now - m_lastRefreshMs) < 350) {
        return;
    }
    m_lastRefreshMs = now;

    if (!m_inputMgrPtrAddr) return;

    bool kbMouse = m_usingKeyboardMouse.load(std::memory_order_relaxed);
    RawBindingEntry raw[kActionCount]{};
    if (!safeReadInputStateAndBindings(m_inputMgrPtrAddr, kbMouse, raw)) {
        return;
    }

    m_usingKeyboardMouse.store(kbMouse, std::memory_order_relaxed);
    for (size_t i = 0; i < kActionCount; ++i) {
        if (raw[i].actionId >= 0) {
            m_bindings[i].actionId = raw[i].actionId;
        }
        if (raw[i].padDevice >= 0 && raw[i].padCode >= 0) {
            m_bindings[i].padDevice = raw[i].padDevice;
            m_bindings[i].padCode = raw[i].padCode;
            m_bindings[i].ioPadMask = RdrInputFormat::padCodeToIoPadMask(raw[i].padCode);
            m_bindings[i].analogOffset = RdrInputFormat::padCodeToAnalogOffset(raw[i].padCode);
            m_bindings[i].padLabel = RdrInputFormat::formatGamepadCode(raw[i].padCode);
        }
        if (raw[i].kbDevice >= 0 && raw[i].kbCode >= 0) {
            m_bindings[i].kbDevice = raw[i].kbDevice;
            m_bindings[i].kbCode = raw[i].kbCode;
            m_bindings[i].kbLabel = RdrInputFormat::formatKeyboardMouseCode(raw[i].kbDevice, raw[i].kbCode);
        }
    }
}

std::wstring RdrInput::displayLabel(GameAction action) const {
    size_t idx = static_cast<size_t>(action);
    if (idx >= kActionCount) return L"?";
    const ActionBindingInfo& b = m_bindings[idx];
    if (m_usingKeyboardMouse.load(std::memory_order_relaxed)) {
        return b.kbLabel.empty() ? L"?" : b.kbLabel;
    }
    return b.padLabel.empty() ? L"?" : b.padLabel;
}

bool RdrInput::triggerAction(GameAction action) {
    size_t idx = static_cast<size_t>(action);
    if (idx >= kActionCount) return false;

    const ActionBindingInfo& b = m_bindings[idx];
    if (m_callbackSlot != nullptr && b.actionId >= 0) {
        uint64_t packed = packPulse(
            static_cast<uint32_t>(b.actionId),
            b.ioPadMask,
            b.analogOffset,
            3u);
        m_pendingPulse.store(packed, std::memory_order_release);
        return true;
    }

    if (!m_fallbackHeld && sendFallbackEvent(action, true)) {
        m_fallbackHeld = true;
        m_fallbackAction = action;
        m_fallbackDownMs = GetTickCount64();
        return true;
    }
    return false;
}

void RdrInput::setHeldAction(GameAction action, bool held) {
    if (!held) {
        clearHeldAction();
        return;
    }
    size_t idx = static_cast<size_t>(action);
    if (idx >= kActionCount) return;
    const ActionBindingInfo& b = m_bindings[idx];
    if (m_callbackSlot != nullptr && b.actionId >= 0) {
        uint64_t packed = packPulse(
            static_cast<uint32_t>(b.actionId),
            b.ioPadMask,
            b.analogOffset,
            4u);
        m_heldAction.store(packed, std::memory_order_release);
    }
}

void RdrInput::clearHeldAction() {
    m_heldAction.store(0, std::memory_order_release);
}

void RdrInput::tickFallbackRelease() {
    if (!m_fallbackHeld) return;
    if (GetTickCount64() - m_fallbackDownMs >= 30) {
        sendFallbackEvent(m_fallbackAction, false);
        m_fallbackHeld = false;
    }
}

bool RdrInput::sendFallbackEvent(GameAction action, bool keyDown) {
    size_t idx = static_cast<size_t>(action);
    if (idx >= kActionCount) return false;
    const ActionBindingInfo& b = m_bindings[idx];

    if (b.kbDevice == 3) {
        INPUT inp{};
        inp.type = INPUT_MOUSE;
        if (b.kbCode == 0) {
            inp.mi.dwFlags = keyDown ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
        } else if (b.kbCode == 1) {
            inp.mi.dwFlags = keyDown ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
        } else if (b.kbCode == 2) {
            inp.mi.dwFlags = keyDown ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP;
        } else if (b.kbCode == 3 || b.kbCode == 4) {
            inp.mi.dwFlags = keyDown ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP;
            inp.mi.mouseData = (b.kbCode == 3) ? XBUTTON1 : XBUTTON2;
        } else {
            return false;
        }
        return SendInput(1, &inp, sizeof(INPUT)) == 1;
    }

    if (b.kbDevice == 2 && b.kbCode > 0 && b.kbCode <= 0xFF) {
        INPUT inp{};
        inp.type = INPUT_KEYBOARD;
        inp.ki.wScan = static_cast<WORD>(b.kbCode & 0x7F);
        inp.ki.dwFlags = KEYEVENTF_SCANCODE
            | ((b.kbCode & 0x80) ? KEYEVENTF_EXTENDEDKEY : 0u)
            | (keyDown ? 0u : KEYEVENTF_KEYUP);
        return SendInput(1, &inp, sizeof(INPUT)) == 1;
    }

    return false;
}

void __cdecl RdrInput::postInputCallback() {
    RdrInput* self = g_activeInputInstance.load(std::memory_order_acquire);
    if (self) {
        self->applyPendingPulseOnGameThread();
    }
}

void RdrInput::applyPendingPulseOnGameThread() {
    uint64_t held = m_heldAction.load(std::memory_order_acquire);
    if (held != 0) {
        uint32_t actionId = 0;
        uint32_t ioPadMask = 0;
        uint8_t analogOffset = 0;
        uint8_t mode = 0;
        unpackPulse(held, actionId, ioPadMask, analogOffset, mode);
        if (mode == 4u) {
            safeInjectNativePulse(m_inputMgrPtrAddr, m_getPadMgrFnAddr, actionId, ioPadMask, analogOffset, 4u);
        }
    }

    uint64_t cur = m_pendingPulse.load(std::memory_order_acquire);
    if (cur == 0) return;

    uint32_t actionId = 0;
    uint32_t ioPadMask = 0;
    uint8_t analogOffset = 0;
    uint8_t framesLeft = 0;
    unpackPulse(cur, actionId, ioPadMask, analogOffset, framesLeft);
    if (framesLeft == 0) {
        m_pendingPulse.compare_exchange_strong(cur, 0, std::memory_order_acq_rel);
        return;
    }

    safeInjectNativePulse(m_inputMgrPtrAddr, m_getPadMgrFnAddr, actionId, ioPadMask, analogOffset, framesLeft);

    uint64_t next = (framesLeft > 1)
        ? packPulse(actionId, ioPadMask, analogOffset, static_cast<uint8_t>(framesLeft - 1))
        : 0ULL;
    m_pendingPulse.compare_exchange_strong(cur, next, std::memory_order_acq_rel);
}
