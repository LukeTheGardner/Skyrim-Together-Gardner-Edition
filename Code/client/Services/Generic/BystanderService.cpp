#include <TiltedOnlinePCH.h>

#include <Services/BystanderService.h>

#include <Events/ConnectedEvent.h>
#include <Events/EventDispatcher.h>
#include <Games/ActorExtension.h>
#include <Games/Events.h>
#include <Gardner/ClassParts.h>
#include <Gardner/GeneratedMovers.h>
#include <Misc/GameVM.h>
#include <Actor.h>
#include <PlayerCharacter.h>

#include <atomic>
#include <mutex>

namespace
{
// A partner's figure, their horse, a creature they have called, or anybody else whom only this session has put here
bool OnlyVisits(TESObjectREFR* apReference) noexcept
{
    auto* pActor = Cast<Actor>(apReference);
    return pActor && pActor->GetExtension()->IsReplica();
}

// A lamp that a partner shoots down falls and lights the oil in this game as well, and no quest asks for it. Its scripts pass on
// who it was. Flames of the partner's figure burn nobody here, their own game reports whom it has burned. If the game forgets
// who it was, each one burns only whom it runs. So nobody burns twice.
bool Burns(const TESObjectREFR* apThing) noexcept
{
    return apThing && apThing->baseForm && std::binary_search(std::begin(Gardner::Fuels), std::end(Gardner::Fuels), apThing->baseForm->formID);
}

// Other rules decide about people. This one is only for things.
bool DoneByVisitor(TESObjectREFR* apTarget, TESObjectREFR* apWho) noexcept
{
    return OnlyVisits(apWho) && !Cast<Actor>(apTarget) && !Burns(apTarget);
}

// Who of them stands in which box. The game counts everybody, and a plate or a trap waits for that number to be zero. With
// somebody in it whom no script has heard, blades would go on after this player has left them.
class Unheard
{
public:
    void Enter(const TESObjectREFR* apBox, const TESObjectREFR* apWho) noexcept
    {
        if (!apBox)
            return;
        Forget(apBox->formID, apWho->formID);
        const Place place{apBox->formID, apWho->formID, apWho->GetHandle().handle.iBits};
        std::scoped_lock _(m_lock);
        if (m_places.size() >= 256)
            m_places.erase(m_places.begin());
        m_places.push_back(place);
    }

    // False if the scripts have heard the step in. Then they need to hear the step out as well.
    bool Leave(const TESObjectREFR* apBox, const TESObjectREFR* apWho) noexcept
    {
        return apBox && Forget(apBox->formID, apWho->formID);
    }

    // Scripts run on threads of their own.
    uint32_t In(const TESObjectREFR* apBox) noexcept
    {
        std::vector<Place> places;
        {
            std::scoped_lock _(m_lock);
            places = m_places;
        }
        uint32_t count = 0;
        for (const Place& place : places)
        {
            if (place.Box != apBox->formID || place.Gone)
                continue;
            // Nobody says that a figure has left when it is gone from the world, or when its box is. If somebody does later,
            // the scripts must not hear that either.
            if (Near(apBox, place.Handle))
                ++count;
            else
                MarkGone(place);
        }
        return count;
    }

private:
    struct Place
    {
        uint32_t Box, Who, Handle;
        bool Gone{};
    };

    void MarkGone(const Place& acPlace) noexcept
    {
        std::scoped_lock _(m_lock);
        for (Place& place : m_places)
            if (place.Box == acPlace.Box && place.Handle == acPlace.Handle)
                place.Gone = true;
    }

    bool Forget(uint32_t aBox, uint32_t aWho) noexcept
    {
        std::scoped_lock _(m_lock);
        return std::erase_if(m_places, [&](const Place& acPlace) { return acPlace.Box == aBox && acPlace.Who == aWho; });
    }

    static bool Near(const TESObjectREFR* apBox, uint32_t aHandle) noexcept
    {
        GamePtr<TESObjectREFR> pWho(TESObjectREFR::GetByHandle(aHandle));
        const TESObjectREFR* pBody = *pWho;
        if (!pBody || pBody->IsDisabled() || !apBox->GetParentCellEx())
            return false;
        if (pBody->GetParentCellEx() == apBox->GetParentCellEx())
            return true;
        const auto* pWorldSpace = apBox->GetWorldSpace();
        return pWorldSpace && pBody->GetWorldSpace() == pWorldSpace &&
               glm::distance(glm::vec3(pBody->position), glm::vec3(apBox->position)) < 8192.f;
    }

    std::mutex m_lock;
    std::vector<Place> m_places;
};

Unheard s_unheard;

// Nobody has seen yet how these three events are laid out in every version of the game. Once this player turns up where the one
// who steps belongs, that place is right. Before that nothing there is touched, and the scripts hear everybody.
bool StepOfVisitor(TESObjectREFR* apWho) noexcept
{
    static std::atomic_bool s_known{};
    if (!s_known && apWho && apWho == PlayerCharacter::Get() && !s_known.exchange(true))
        spdlog::info("The steps into trigger boxes read as expected");
    return s_known && OnlyVisits(apWho);
}

// Every step into a box needs its step out, so all three are left out alike. Some scripts count who is inside.
bool LeftOut(const TESTriggerEvent& acEvent) noexcept
{
    return StepOfVisitor(acEvent.pActionRef);
}

bool LeftOut(const TESTriggerEnterEvent& acEvent) noexcept
{
    if (!StepOfVisitor(acEvent.pActionRef))
        return false;
    s_unheard.Enter(acEvent.pTrigger, acEvent.pActionRef);
    return true;
}

bool LeftOut(const TESTriggerLeaveEvent& acEvent) noexcept
{
    if (!StepOfVisitor(acEvent.pActionRef))
        return false;
    return s_unheard.Leave(acEvent.pTrigger, acEvent.pActionRef);
}

bool LeftOut(const TESHitEvent& acEvent) noexcept
{
    return DoneByVisitor(acEvent.hit, acEvent.hitter);
}

bool LeftOut(const TESMagicEffectApplyEvent& acEvent) noexcept
{
    return DoneByVisitor(acEvent.hTarget, acEvent.hCaster);
}

// The game's script machine listens to every kind of event with a part of its own. Each part has a table with its class, its end
// and what it does with an event. Only the last one is replaced, and everybody else who listens hears all as before.
template <class T> struct Ear
{
    using TOnEvent = BSTEventResult(BSTEventSink<T>*, const T*, const EventDispatcher<T>*);

    // Only once. A plugin may have put a table of its own over this one since, which still leads here.
    static void Cover(void* apPart) noexcept
    {
        if (s_pOwn)
            return;
        std::atomic_ref<const uintptr_t*> table(*static_cast<const uintptr_t**>(apPart));
        s_pOwn = table;
        s_table[0] = s_pOwn[-1];
        s_table[1] = s_pOwn[0];
        s_table[2] = reinterpret_cast<uintptr_t>(&OnEvent);
        table = &s_table[1];
    }

private:
    static BSTEventResult OnEvent(BSTEventSink<T>* apScripts, const T* apEvent, const EventDispatcher<T>* apSender)
    {
        if (apEvent && LeftOut(*apEvent))
            return BSTEventResult::kOk;
        return reinterpret_cast<TOnEvent*>(s_pOwn[1])(apScripts, apEvent, apSender);
    }

    static inline const uintptr_t* s_pOwn;
    static inline uintptr_t s_table[3];
};

using TCount = uint32_t(__fastcall*)(BSScript::IVirtualMachine*, uint32_t, const TESObjectREFR*);
TCount s_pCount{};

uint32_t __fastcall HookCount(BSScript::IVirtualMachine* apMachine, uint32_t aStack, const TESObjectREFR* apBox) noexcept
{
    const uint32_t count = s_pCount(apMachine, aStack, apBox);
    return count && apBox ? count - std::min(count, s_unheard.In(apBox)) : count;
}
}

BystanderService::BystanderService(entt::dispatcher& aDispatcher) noexcept
{
    m_connectedConnection = aDispatcher.sink<ConnectedEvent>().connect<&BystanderService::OnConnected>(this);
}

void* BystanderService::CountHeard(void* apCount) noexcept
{
    if (apCount && apCount != &HookCount)
        s_pCount = reinterpret_cast<TCount>(apCount);
    return apCount ? &HookCount : nullptr;
}

// Once in place it stays. A figure that is left for a moment at the end of a session still walks out of its box unheard, and
// without any figures nothing is left out.
void BystanderService::OnConnected(const ConnectedEvent&) noexcept
{
    auto* pScripts = reinterpret_cast<uint8_t*>(GameVM::Get());
    const auto trigger = Gardner::PlaceOfParent(pScripts, ".?AV?$BSTEventSink@UTESTriggerEvent@@@@");
    const auto enter = Gardner::PlaceOfParent(pScripts, ".?AV?$BSTEventSink@UTESTriggerEnterEvent@@@@");
    const auto leave = Gardner::PlaceOfParent(pScripts, ".?AV?$BSTEventSink@UTESTriggerLeaveEvent@@@@");
    const auto hit = Gardner::PlaceOfParent(pScripts, ".?AV?$BSTEventSink@UTESHitEvent@@@@");
    const auto magic = Gardner::PlaceOfParent(pScripts, ".?AV?$BSTEventSink@UTESMagicEffectApplyEvent@@@@");
    if (!trigger || !enter || !leave || !hit || !magic)
    {
        spdlog::error("The script machine of this game looks different. Its scripts may take a partner's figure for the player.");
        return;
    }
    Ear<TESTriggerEvent>::Cover(pScripts + *trigger);
    Ear<TESTriggerEnterEvent>::Cover(pScripts + *enter);
    Ear<TESTriggerLeaveEvent>::Cover(pScripts + *leave);
    Ear<TESHitEvent>::Cover(pScripts + *hit);
    Ear<TESMagicEffectApplyEvent>::Cover(pScripts + *magic);
}
