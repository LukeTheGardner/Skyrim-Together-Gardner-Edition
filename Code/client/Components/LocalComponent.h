#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

#include <Structs/ActionEvent.h>
#include <Gardner/Pursuit.h>
#include <Gardner/NpcHealth.h>
#include <Gardner/Encounter.h>
#include <Gardner/Routine.h>
#include <Gardner/Need.h>
#include <Gardner/Rest.h>

struct LocalComponent
{
    LocalComponent(uint32_t aId, uint32_t aOwnershipEpoch) noexcept
        : Id(aId)
        , OwnershipEpoch(aOwnershipEpoch)
    {
    }

    uint32_t Id;
    uint32_t OwnershipEpoch;
    uint64_t LastHealthSequence{};
    bool ConfirmHealth{};
    Gardner::VitalPulse Pulse{};
    Gardner::Pursuit Fight{};
    Gardner::Aim Aim{};
    uint32_t ObservedPlayerTarget{};
    uint64_t NextTargetReport{};
    uint64_t FoughtAt{};
    struct Aftermath
    {
        uint32_t Attacker{};
        uint64_t Membership{}, At{};
    } Review{};
    Gardner::Revival RevivalCheck{};
    Gardner::TemporaryRevival TemporaryCheck{};
    Gardner::Routine RoutineCheck{};
    Gardner::Rise Rise{};
    Gardner::BodyWatch Body{};
    ActionEvent CurrentAction;
    bool IsDead = false;
    bool Falls = false; // They were dead at the last look, but nobody has heard of it yet.
    bool IsWeaponDrawn = false;
};
