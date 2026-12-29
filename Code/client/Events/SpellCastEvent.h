#pragma once

/**
 * @brief Dispatched when a spell has been cast locally.
 *
 * It can wait for a whole loading screen, and the caster may be gone after that. So it names them instead of pointing at them.
 */
struct SpellCastEvent
{
    SpellCastEvent(uint32_t aCasterFormId, int32_t aCastingSource, uint32_t aSpellId, uint32_t aDesiredTargetID)
        : CasterFormId(aCasterFormId)
        , CastingSource(aCastingSource)
        , SpellId(aSpellId)
        , DesiredTargetID(aDesiredTargetID)
    {
    }

    uint32_t CasterFormId;
    int32_t CastingSource;
    uint32_t SpellId;
    uint32_t DesiredTargetID;
};
