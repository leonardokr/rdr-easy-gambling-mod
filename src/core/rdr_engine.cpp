#include "core/rdr_engine.hpp"

#include <windows.h>
#include <cstring>
#include <cctype>

namespace {

constexpr size_t kThrOffThreadId  = 0x08;
constexpr size_t kThrOffProgHash  = 0x10;
constexpr size_t kThrOffState     = 0x14;
constexpr size_t kThrOffStackSize = 0x58;
constexpr size_t kThrOffStackPtr  = 0x70;

/**
 * Pointer and size of an executable .text section slice.
 */
struct TextSection {
    const uint8_t* start = nullptr;
    size_t size = 0;
};

/**
 * Locates the .text section bounds inside the given loaded PE module.
 */
TextSection getTextSection(HMODULE hMod) {
    TextSection res;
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

/**
 * Resolves a RIP-relative 32-bit displacement located at dispPtr where nextRip is dispPtr + 4.
 */
uintptr_t resolveRipRel32(const uint8_t* dispPtr) {
    int32_t disp = 0;
    std::memcpy(&disp, dispPtr, sizeof(disp));
    uintptr_t nextRip = reinterpret_cast<uintptr_t>(dispPtr + 4);
    return static_cast<uintptr_t>(static_cast<intptr_t>(nextRip) + disp);
}

/**
 * Computes lowercase Jenkins one-at-a-time (JOAAT) hash matching RAGE's atStringHash.
 */
uint32_t joaatLower(const char* str) {
    uint32_t h = 0;
    for (size_t i = 0; str[i] != '\0' && i < 128; ++i) {
        unsigned char c = static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(str[i])));
        h += c;
        h += (h << 10);
        h ^= (h >> 6);
    }
    h += (h << 3);
    h ^= (h >> 11);
    h += (h << 15);
    return h;
}

/**
 * Converts a UTF-8 byte sequence into a UTF-16 std::wstring.
 */
std::wstring utf8ToWide(const char* utf8) {
    if (!utf8 || utf8[0] == '\0') return {};
    int len = static_cast<int>(strnlen(utf8, 128));
    if (len <= 0) return {};
    int needed = MultiByteToWideChar(CP_UTF8, 0, utf8, len, nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8, len, out.data(), needed);
    return out;
}

/**
 * Scans .text for scrThread::Kill and returns the address of rage::scrThread::sm_Threads.
 */
uintptr_t findSmThreads(const TextSection& text) {
    if (!text.start || text.size < 32) return 0;
    for (size_t i = 0; i + 17 <= text.size; ++i) {
        const uint8_t* p = text.start + i;
        if (p[0] == 0x8B && p[1] == 0xD6 &&
            p[2] == 0x48 && p[3] == 0x8B && p[4] == 0x05 &&
            p[9] == 0x48 && p[10] == 0x8B && p[11] == 0x0C && p[12] == 0x03 &&
            p[13] == 0x4C && p[14] == 0x89 && p[15] == 0x79 && p[16] == 0x38) {
            return resolveRipRel32(p + 5);
        }
    }
    return 0;
}

/**
 * Scans .text for GetActorEnum and extracts g_ObjectHandleTable and g_ActorTable addresses.
 */
void findActorHandleTables(const TextSection& text, uintptr_t& outObjTable, uintptr_t& outActorTable) {
    if (!text.start || text.size < 80) return;
    for (size_t i = 0; i + 64 <= text.size; ++i) {
        const uint8_t* p = text.start + i;
        if (p[0] == 0x48 && p[1] == 0x8B && p[2] == 0x05 &&
            p[7] == 0x0F && p[8] == 0xB7 && p[9] == 0xD1 &&
            p[10] == 0x48 && p[11] == 0x03 && p[12] == 0xD2 &&
            p[13] == 0xC1 && p[14] == 0xE9 && p[15] == 0x10 &&
            p[16] == 0x66 && p[17] == 0x39 && p[18] == 0x4C && p[19] == 0xD0 && p[20] == 0x08 &&
            p[27] == 0x48 && p[28] == 0x8B && p[29] == 0x04 && p[30] == 0xD0 &&
            p[31] == 0x0F && p[32] == 0xB6 && p[33] == 0x48 && p[34] == 0x2C &&
            p[35] == 0x80 && p[36] == 0xF9 && p[37] == 0x0F &&
            p[49] == 0x8B && p[50] == 0x88 && p[51] == 0xB0 && p[52] == 0x00 &&
            p[55] == 0x4C && p[56] == 0x8B && p[57] == 0x05) {
            outObjTable = resolveRipRel32(p + 3);
            outActorTable = resolveRipRel32(p + 58);
            return;
        }
    }
}

/**
 * Scans .text for GET_ACTOR_ENUM_STRING and extracts the actor enum pointer array and count addresses.
 */
void findActorEnumTable(const TextSection& text, uintptr_t& outTable, uintptr_t& outCount) {
    if (!text.start || text.size < 40) return;
    for (size_t i = 0; i + 35 <= text.size; ++i) {
        const uint8_t* p = text.start + i;
        if (p[0] == 0x0F && p[1] == 0xB7 && p[2] == 0x15 &&
            p[7] == 0x3B && p[8] == 0xC2 && p[9] == 0x7D && p[10] == 0x24 &&
            p[11] == 0x8B && p[12] == 0xD0 &&
            p[13] == 0x48 && p[14] == 0x8B && p[15] == 0x05 &&
            p[20] == 0x48 && p[21] == 0x8B && p[22] == 0x0C && p[23] == 0xD0 &&
            p[24] == 0x48 && p[25] == 0x85 && p[26] == 0xC9 &&
            p[29] == 0x48 && p[30] == 0x8B && p[31] == 0x01 &&
            p[32] == 0xFF && p[33] == 0x50 && p[34] == 0x78) {
            outCount = resolveRipRel32(p + 3);
            outTable = resolveRipRel32(p + 16);
            return;
        }
    }
}

/**
 * Scans .text for FSCommand:Getstring and returns the address of g_StringTableManager.
 */
uintptr_t findStringTableManager(const TextSection& text) {
    if (!text.start || text.size < 20) return 0;
    for (size_t i = 0; i + 17 <= text.size; ++i) {
        const uint8_t* p = text.start + i;
        if (p[0] == 0x41 && p[1] == 0x83 && p[2] == 0x7B && p[3] == 0x10 && p[4] == 0x01 &&
            p[5] == 0x48 && p[6] == 0x8B && p[7] == 0x35 &&
            p[12] == 0x74 && p[13] == 0x09 && p[14] == 0x48 && p[15] == 0x8D && p[16] == 0x3D) {
            return resolveRipRel32(p + 8);
        }
    }
    return 0;
}

/**
 * Searches a single RDR1 StringTable chained hash map for keyHash and returns its UTF-8 string.
 */
const char* lookupInSingleStringTable(uintptr_t tablePtr, uint32_t keyHash) {
    if (tablePtr < 0x10000) return nullptr;
    uintptr_t mapPtr = *reinterpret_cast<const uintptr_t*>(tablePtr + 0x10);
    if (mapPtr < 0x10000) return nullptr;

    uint32_t bucketCount = *reinterpret_cast<const uint32_t*>(mapPtr);
    uintptr_t bucketsPtr = *reinterpret_cast<const uintptr_t*>(mapPtr + 0x08);
    if (bucketCount == 0 || bucketCount > 1000000 || bucketsPtr < 0x10000) return nullptr;

    uintptr_t node = *reinterpret_cast<const uintptr_t*>(bucketsPtr + static_cast<size_t>(keyHash % bucketCount) * 8);
    for (int step = 0; node >= 0x10000 && step < 4096; ++step) {
        if (*reinterpret_cast<const uint32_t*>(node) == keyHash) {
            uintptr_t entry = *reinterpret_cast<const uintptr_t*>(node + 0x08);
            if (entry >= 0x10000) {
                const char* str = *reinterpret_cast<const char* const*>(entry + 0x08);
                if (reinterpret_cast<uintptr_t>(str) >= 0x10000 && str[0] != '\0') {
                    return str;
                }
            }
            return nullptr;
        }
        node = *reinterpret_cast<const uintptr_t*>(node + 0x10);
    }
    return nullptr;
}

/**
 * Looks up a localized UTF-8 string across all loaded tables inside g_StringTableManager.
 */
const char* lookupStringTableManager(uintptr_t mgrPtr, uint32_t keyHash) {
    if (mgrPtr < 0x10000) return nullptr;

    uint32_t cnt1 = *reinterpret_cast<const uint32_t*>(mgrPtr + 0x68);
    if (cnt1 <= 16) {
        for (uint32_t i = 0; i < cnt1; ++i) {
            uintptr_t tbl = *reinterpret_cast<const uintptr_t*>(mgrPtr + 0x48 + static_cast<size_t>(i) * 8);
            if (const char* s = lookupInSingleStringTable(tbl, keyHash)) return s;
        }
    }

    if (const char* s = lookupInSingleStringTable(mgrPtr + 0x20, keyHash)) return s;

    uint32_t cnt2 = *reinterpret_cast<const uint32_t*>(mgrPtr + 0xF0);
    if (cnt2 <= 32) {
        for (uint32_t i = 0; i < cnt2; ++i) {
            uintptr_t tbl = *reinterpret_cast<const uintptr_t*>(mgrPtr + 0x70 + static_cast<size_t>(i) * 8);
            if (const char* s = lookupInSingleStringTable(tbl, keyHash)) return s;
        }
    }
    return nullptr;
}

/**
 * Resolves an actor handle to a UTF-8 display name under SEH protection using pure read-only lookups.
 */
bool safeReadActorDisplayName(
    uint32_t actorHandle,
    uintptr_t objTableAddr,
    uintptr_t actorTableAddr,
    uintptr_t enumTableAddr,
    uintptr_t enumCountAddr,
    uintptr_t strMgrAddr,
    char* outBuf,
    size_t outBufSize)
{
    __try {
        if (!actorHandle || !objTableAddr || !actorTableAddr || !enumTableAddr || !enumCountAddr || !strMgrAddr) {
            return false;
        }

        uintptr_t objTable = *reinterpret_cast<const uintptr_t*>(objTableAddr);
        uintptr_t actorTable = *reinterpret_cast<const uintptr_t*>(actorTableAddr);
        uintptr_t enumTable = *reinterpret_cast<const uintptr_t*>(enumTableAddr);
        uint16_t enumCount = *reinterpret_cast<const uint16_t*>(enumCountAddr);
        uintptr_t strMgr = *reinterpret_cast<const uintptr_t*>(strMgrAddr);
        if (objTable < 0x10000 || actorTable < 0x10000 || enumTable < 0x10000 || enumCount == 0 || strMgr < 0x10000) {
            return false;
        }

        uint16_t objIdx = static_cast<uint16_t>(actorHandle & 0xFFFFu);
        uint16_t objGen = static_cast<uint16_t>(actorHandle >> 16);
        uintptr_t objEntry = objTable + static_cast<size_t>(objIdx) * 16;
        if (*reinterpret_cast<const uint16_t*>(objEntry + 8) != objGen) return false;

        uintptr_t objPtr = *reinterpret_cast<const uintptr_t*>(objEntry);
        if (objPtr < 0x10000) return false;

        uint8_t objType = *reinterpret_cast<const uint8_t*>(objPtr + 0x2C);
        int32_t actorEnum = -1;

        if (objType == 0x0F) {
            uint32_t subHandle = *reinterpret_cast<const uint32_t*>(objPtr + 0xB0);
            uint16_t subIdx = static_cast<uint16_t>(subHandle & 0xFFFFu);
            uint16_t subGen = static_cast<uint16_t>(subHandle >> 16);
            uintptr_t subEntry = actorTable + static_cast<size_t>(subIdx) * 16;
            if (*reinterpret_cast<const uint16_t*>(subEntry + 8) != subGen) return false;
            uintptr_t subObj = *reinterpret_cast<const uintptr_t*>(subEntry);
            if (subObj < 0x10000) return false;
            actorEnum = *reinterpret_cast<const int32_t*>(subObj + 0x108);
        } else if (objType == 0x18) {
            uintptr_t holder = *reinterpret_cast<const uintptr_t*>(objPtr + 0x80);
            uint32_t subHandle = (holder >= 0x10000) ? *reinterpret_cast<const uint32_t*>(holder + 0x24) : 0;
            uint16_t subIdx = static_cast<uint16_t>(subHandle & 0xFFFFu);
            uint16_t subGen = static_cast<uint16_t>(subHandle >> 16);
            uintptr_t subEntry = actorTable + static_cast<size_t>(subIdx) * 16;
            if (*reinterpret_cast<const uint16_t*>(subEntry + 8) != subGen) return false;
            uintptr_t subObj = *reinterpret_cast<const uintptr_t*>(subEntry);
            if (subObj < 0x10000) return false;
            actorEnum = *reinterpret_cast<const int32_t*>(subObj + 0x108);
        } else if (objType == 0x1D) {
            actorEnum = *reinterpret_cast<const int32_t*>(objPtr + 0x70);
        }

        if (actorEnum < 0 || actorEnum >= static_cast<int32_t>(enumCount)) return false;

        uintptr_t enumObj = *reinterpret_cast<const uintptr_t*>(enumTable + static_cast<size_t>(actorEnum) * 8);
        if (enumObj < 0x10000) return false;
        uintptr_t nameHolder = *reinterpret_cast<const uintptr_t*>(enumObj + 0x18);
        if (nameHolder < 0x10000) return false;
        const char* enumKey = *reinterpret_cast<const char* const*>(nameHolder + 0x10);
        if (reinterpret_cast<uintptr_t>(enumKey) < 0x10000 || enumKey[0] == '\0') return false;

        uint32_t hash = joaatLower(enumKey);
        const char* localized = lookupStringTableManager(strMgr, hash);
        if (!localized || localized[0] == '\0') return false;

        size_t len = strnlen(localized, outBufSize - 1);
        std::memcpy(outBuf, localized, len);
        outBuf[len] = '\0';
        return len > 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

/**
 * Traverses rage::scrThread::sm_Threads under SEH protection, locates an active thread
 * with matching progHash, validates its static stack layout, and copies maxSlots values.
 */
bool safeCopyScriptStack(
    uintptr_t smThreadsAddr,
    uint32_t progHash,
    size_t minStackSlots,
    RdrEngine::StackValidator validator,
    int32_t* outStack,
    size_t maxSlots)
{
    __try {
        if (!smThreadsAddr || !outStack || maxSlots == 0) return false;

        uintptr_t arrPtr = *reinterpret_cast<const uintptr_t*>(smThreadsAddr);
        uint16_t arrCnt  = *reinterpret_cast<const uint16_t*>(smThreadsAddr + 8);
        if (!arrPtr || arrCnt == 0 || arrCnt > 1024) return false;

        const uintptr_t* threads = reinterpret_cast<const uintptr_t*>(arrPtr);
        for (uint16_t i = 0; i < arrCnt; ++i) {
            uintptr_t thr = threads[i];
            if (thr < 0x10000) continue;

            uint32_t tid   = *reinterpret_cast<const uint32_t*>(thr + kThrOffThreadId);
            uint32_t phash = *reinterpret_cast<const uint32_t*>(thr + kThrOffProgHash);
            uint32_t state = *reinterpret_cast<const uint32_t*>(thr + kThrOffState);
            if (tid == 0 || phash != progHash || state == 2) continue;

            uint32_t stkSize = *reinterpret_cast<const uint32_t*>(thr + kThrOffStackSize);
            uintptr_t stkPtr = *reinterpret_cast<const uintptr_t*>(thr + kThrOffStackPtr);
            if (stkSize < minStackSlots || stkSize < maxSlots || stkPtr < 0x10000) continue;

            const int32_t* stk = reinterpret_cast<const int32_t*>(stkPtr);
            if (validator && !validator(stk, stkSize)) continue;

            std::memcpy(outStack, stk, maxSlots * sizeof(int32_t));
            return true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return false;
}

/**
 * Traverses rage::scrThread::sm_Threads under SEH protection, validates the matching
 * script stack, and invokes mutator to perform bounded in-place updates.
 */
bool safeMutateScriptStack(
    uintptr_t smThreadsAddr,
    uint32_t progHash,
    size_t minStackSlots,
    RdrEngine::StackValidator validator,
    RdrEngine::StackMutator mutator,
    void* userData)
{
    __try {
        if (!smThreadsAddr || !mutator) return false;

        uintptr_t arrPtr = *reinterpret_cast<const uintptr_t*>(smThreadsAddr);
        uint16_t arrCnt  = *reinterpret_cast<const uint16_t*>(smThreadsAddr + 8);
        if (!arrPtr || arrCnt == 0 || arrCnt > 1024) return false;

        const uintptr_t* threads = reinterpret_cast<const uintptr_t*>(arrPtr);
        for (uint16_t i = 0; i < arrCnt; ++i) {
            uintptr_t thr = threads[i];
            if (thr < 0x10000) continue;

            uint32_t tid   = *reinterpret_cast<const uint32_t*>(thr + kThrOffThreadId);
            uint32_t phash = *reinterpret_cast<const uint32_t*>(thr + kThrOffProgHash);
            uint32_t state = *reinterpret_cast<const uint32_t*>(thr + kThrOffState);
            if (tid == 0 || phash != progHash || state == 2) continue;

            uint32_t stkSize = *reinterpret_cast<const uint32_t*>(thr + kThrOffStackSize);
            uintptr_t stkPtr = *reinterpret_cast<const uintptr_t*>(thr + kThrOffStackPtr);
            if (stkSize < minStackSlots || stkPtr < 0x10000) continue;

            int32_t* stk = reinterpret_cast<int32_t*>(stkPtr);
            if (validator && !validator(stk, stkSize)) continue;

            return mutator(stk, stkSize, userData);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return false;
}

}

bool RdrEngine::init() {
    HMODULE hMain = GetModuleHandleW(nullptr);
    TextSection text = getTextSection(hMain);
    if (!text.start || text.size == 0) return false;

    m_smThreadsAddr = findSmThreads(text);
    findActorHandleTables(text, m_objectHandleTableAddr, m_actorTableAddr);
    findActorEnumTable(text, m_actorEnumTableAddr, m_actorEnumCountAddr);
    m_stringTableMgrAddr = findStringTableManager(text);

    if (m_smThreadsAddr != 0) {
        m_input.init();
    }

    return m_smThreadsAddr != 0;
}

void RdrEngine::shutdown() {
    m_input.shutdown();
}

bool RdrEngine::copyScriptStack(
    uint32_t progHash,
    size_t minStackSlots,
    StackValidator validator,
    int32_t* outStack,
    size_t maxSlots) const
{
    return safeCopyScriptStack(m_smThreadsAddr, progHash, minStackSlots, validator, outStack, maxSlots);
}

bool RdrEngine::mutateScriptStack(
    uint32_t progHash,
    size_t minStackSlots,
    StackValidator validator,
    StackMutator mutator,
    void* userData) const
{
    return safeMutateScriptStack(m_smThreadsAddr, progHash, minStackSlots, validator, mutator, userData);
}

std::wstring RdrEngine::resolveActorDisplayName(uint32_t actorHandle) const {
    char utf8Name[128] = {};
    if (!safeReadActorDisplayName(
            actorHandle,
            m_objectHandleTableAddr,
            m_actorTableAddr,
            m_actorEnumTableAddr,
            m_actorEnumCountAddr,
            m_stringTableMgrAddr,
            utf8Name,
            sizeof(utf8Name))) {
        return {};
    }
    return utf8ToWide(utf8Name);
}
