#include <TiltedOnlinePCH.h>

#include <Services/BodyService.h>
#include <Services/TransportService.h>

#include <Events/UpdateEvent.h>
#include <Messages/NotifyBodyRest.h>
#include <Messages/RequestBodyRest.h>

#include <Actor.h>
#include <NetImmerse/NiNode.h>
#include <Components.h>
#include <Systems/OwnershipSystem.h>
#include <World.h>

namespace
{
// A body falls with its bones. The reference stays behind where the actor stood.
NiPoint3 PlaceOfBody(Actor* apActor) noexcept
{
    auto* pModel = apActor->GetNiNode();
    if (!pModel)
        return apActor->position;
    for (const char* pName : {"NPC COM [COM ]", "NPC Pelvis [Pelv]"})
    {
        BSFixedString name(pName);
        if (const auto* pBone = pModel->GetByName(name))
            return pBone->worldTranslate;
    }
    return apActor->position;
}
}

BodyService::BodyService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&BodyService::OnUpdate>(this);
    m_restConnection = aDispatcher.sink<NotifyBodyRest>().connect<&BodyService::OnBodyRest>(this);
}

void BodyService::OnUpdate(const UpdateEvent&) noexcept
{
    if (!m_transport.IsOnline())
    {
        m_nextLook = 0; // another server can have an earlier clock
        return;
    }
    const auto tick = m_world.GetTick();
    if (tick < m_nextLook)
        return;
    m_nextLook = tick + 100;

    auto view = m_world.view<FormIdComponent, LocalComponent>();
    for (auto entity : view)
    {
        auto& local = view.get<LocalComponent>(entity);
        if (!local.Body.Falls())
            continue;
        auto* pActor = Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(entity).Id));
        if (!local.IsDead || !pActor || !pActor->IsDead() || pActor->IsDisabled() || pActor->IsDeleted() || !pActor->GetNiNode())
        {
            local.Body = {};
            continue;
        }
        const auto place = PlaceOfBody(pActor);
        if (!local.Body.See(tick, place.x, place.y, place.z))
            continue;
        RequestBodyRest request;
        request.Rest.Id = local.Id;
        request.Rest.OwnershipEpoch = local.OwnershipEpoch;
        request.Rest.Position = glm::vec3(place.x, place.y, place.z);
        m_transport.Send(request);
    }
}

// Whoever saw it fall keeps their own body where it lies, and what is in it is the same one everywhere. This only tells how far apart
// they are, so that a playtest can show whether that ever matters.
void BodyService::OnBodyRest(const NotifyBodyRest& acMessage) noexcept
{
    const auto entity = OwnershipSystem::AcceptRemoteUpdate(m_world, acMessage.Rest.Id, acMessage.Rest.OwnershipEpoch);
    const auto* pForm = entity ? m_world.try_get<FormIdComponent>(*entity) : nullptr;
    auto* pActor = pForm ? Cast<Actor>(TESForm::GetById(pForm->Id)) : nullptr;
    if (!pActor || !pActor->IsDead() || !pActor->GetNiNode())
        return;
    const auto here = PlaceOfBody(pActor);
    const glm::vec3 between = glm::vec3(here.x, here.y, here.z) - acMessage.Rest.Position;
    spdlog::info("Body {:X} lies {:.0f} away from its place in the owner's game, {:.0f} of it in height", pActor->formID, glm::length(between), between.z);
}
