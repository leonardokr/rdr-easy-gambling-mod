#pragma once

#include <cstdint>
#include <cstddef>
#include <string>

#include "core/rdr_input.hpp"

/**
 * Shared read-only RAGE engine reader for Red Dead Redemption (PC x64).
 *
 * Locates rage::scrThread::sm_Threads, actor handle/enum tables, and g_StringTableManager
 * via unique .text AOB signatures, and exposes SEH-protected script stack copying and
 * localized NPC name resolution for all gambling minigame modules.
 */
class RdrEngine {
public:
    /**
     * Callback validating that a candidate script thread's static stack matches
     * expected array headers before copying. Runs inside an SEH __try block.
     */
    using StackValidator = bool (*)(const int32_t* stack, size_t stackSize);

    /**
     * Callback allowed to mutate validated slots inside a script thread's static stack
     * under SEH protection (e.g. shuffling undealt cards in the poker deck).
     */
    using StackMutator = bool (*)(int32_t* stack, size_t stackSize, void* userData);

    /**
     * Scans RDR.exe .text for sm_Threads, actor handle/enum tables, and StringTableManager.
     * Returns true once sm_Threads is resolved.
     */
    bool init();

    /**
     * Releases any native input hooks cleanly prior to DLL unload.
     */
    void shutdown();

    /**
     * Returns true if sm_Threads has been resolved.
     */
    bool isInitialized() const { return m_smThreadsAddr != 0; }

    /**
     * Accesses the shared native RDR1 input reader and action injector.
     */
    RdrInput& input() { return m_input; }
    const RdrInput& input() const { return m_input; }

    /**
     * Locates an active script thread matching progHash with at least minStackSlots slots,
     * runs optional validator under SEH protection, and copies maxSlots int32 values into outStack.
     */
    bool copyScriptStack(
        uint32_t progHash,
        size_t minStackSlots,
        StackValidator validator,
        int32_t* outStack,
        size_t maxSlots) const;

    /**
     * Locates an active script thread matching progHash, validates its static stack layout,
     * and invokes mutator under SEH protection to perform bounded in-place updates.
     */
    bool mutateScriptStack(
        uint32_t progHash,
        size_t minStackSlots,
        StackValidator validator,
        StackMutator mutator,
        void* userData) const;

    /**
     * Resolves an RDR1 actor handle to its localized display name via pure read-only
     * traversal of the actor handle tables and StringTableManager.
     */
    std::wstring resolveActorDisplayName(uint32_t actorHandle) const;

private:
    uintptr_t m_smThreadsAddr = 0;
    uintptr_t m_objectHandleTableAddr = 0;
    uintptr_t m_actorTableAddr = 0;
    uintptr_t m_actorEnumTableAddr = 0;
    uintptr_t m_actorEnumCountAddr = 0;
    uintptr_t m_stringTableMgrAddr = 0;
    RdrInput m_input;
};
