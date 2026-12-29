#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

#include <Gardner/Realm.h>

// The world an NPC or an object belongs to. Players carry none, they are there for everybody.
struct RealmComponent
{
    Gardner::Realm Home{};
    // A horse that a player rides. Everybody can see somebody on horseback, so they see this horse as well.
    bool Shown{};
};

// A horse or a companion of one player whose party has another one with the same reference. Its home is the world this player has
// when they are alone. Their partners see the horse only under them, like everybody else, and the companion while they travel together.
struct OwnOneComponent
{
};
