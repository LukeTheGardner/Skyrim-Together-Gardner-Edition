#include <GameServer.h>
#include <Gardner/Travel.h>

#include <Services/OverlayService.h>

#include <ChatMessageTypes.h>

#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/SendChatMessageRequest.h>
#include <Messages/PlayerDialogueRequest.h>
#include <Messages/NotifyPlayerDialogue.h>
#include <Messages/TeleportRequest.h>
#include <Messages/NotifyTeleport.h>
#include <Messages/RequestPlayerHealthUpdate.h>
#include <Messages/NotifyPlayerHealthUpdate.h>

#include "Game/Player.h"

#include <regex>
#include <cmath>


OverlayService::OverlayService(World& aWorld, entt::dispatcher& aDispatcher)
    : m_world(aWorld)
{
    m_chatMessageConnection = aDispatcher.sink<PacketEvent<SendChatMessageRequest>>().connect<&OverlayService::HandleChatMessage>(this);
    m_playerDialogueConnection = aDispatcher.sink<PacketEvent<PlayerDialogueRequest>>().connect<&OverlayService::OnPlayerDialogue>(this);
    m_teleportConnection = aDispatcher.sink<PacketEvent<TeleportRequest>>().connect<&OverlayService::OnTeleport>(this);
    m_playerHealthConnection = aDispatcher.sink<PacketEvent<RequestPlayerHealthUpdate>>().connect<&OverlayService::OnPlayerHealthUpdate>(this);
}

void sendPlayerMessage(const ChatMessageType acType, const String acContent, Player* aSendingPlayer) noexcept
{
    NotifyChatMessageBroadcast notifyMessage{};

    std::regex escapeHtml{"<[^>]+>\\s+(?=<)|<[^>]+>"};
    notifyMessage.MessageType = acType;
    notifyMessage.PlayerName = std::regex_replace(aSendingPlayer->GetUsername(), escapeHtml, "");
    notifyMessage.ChatMessage = std::regex_replace(acContent, escapeHtml, "");

    auto character = aSendingPlayer->GetCharacter();

    switch (notifyMessage.MessageType)
    {
    case kGlobalChat: GameServer::Get()->SendToPlayers(notifyMessage); break;

    case kSystemMessage: spdlog::error("PlayerId {} attempted to send a System Message.", aSendingPlayer->GetId()); break;

    case kPlayerDialogue: GameServer::Get()->SendToParty(notifyMessage, aSendingPlayer->GetParty()); break;

    case kPartyChat: GameServer::Get()->SendToParty(notifyMessage, aSendingPlayer->GetParty()); break;

    case kLocalChat:
        if (character)
        {
            if (!GameServer::Get()->SendToPlayersInRange(notifyMessage, *character))
                spdlog::error("{}: SendToPlayersInRange failed", __FUNCTION__);
        }
        break;
    default: spdlog::error("{} is not a known MessageType", static_cast<uint64_t>(notifyMessage.MessageType)); break;
    }
}

void OverlayService::HandleChatMessage(const PacketEvent<SendChatMessageRequest>& acMessage) const noexcept
{
    auto [canceled, reason] = m_world.GetScriptService().HandleChatMessage(*acMessage.pPlayer->GetCharacter(), acMessage.Packet.ChatMessage);
    if (canceled)
        return;

    sendPlayerMessage(acMessage.Packet.MessageType, acMessage.Packet.ChatMessage, acMessage.pPlayer);
}

void OverlayService::OnPlayerDialogue(const PacketEvent<PlayerDialogueRequest>& acMessage) const noexcept
{
    sendPlayerMessage(kPlayerDialogue, acMessage.Packet.Text, acMessage.pPlayer);
}

void OverlayService::OnTeleport(const PacketEvent<TeleportRequest>& acMessage) const noexcept
{
    if (!acMessage.Packet.Ticket || !acMessage.pPlayer->GetCharacter())
        return;
    auto* target = m_world.GetPlayerManager().GetById(acMessage.Packet.PlayerId);
    const auto& party = acMessage.pPlayer->GetParty().JoinedPartyId;
    NotifyTeleport response{};
    response.Position = glm::vec3(0.f);
    response.Ticket = acMessage.Packet.Ticket;
    // Only a party knows where its members are.
    if (target && target != acMessage.pPlayer && party && target->GetParty().JoinedPartyId == party && target->GetCharacter())
    {
        const auto actor = *target->GetCharacter();
        if (m_world.valid(actor) && m_world.all_of<MovementComponent, CellIdComponent, OwnerComponent, CharacterComponent>(actor))
        {
            const auto& destination = m_world.get<CellIdComponent>(actor);
            const auto& current = target->GetCellComponent();
            const auto& movement = m_world.get<MovementComponent>(actor);
            const auto& owner = m_world.get<OwnerComponent>(actor);
            const auto& character = m_world.get<CharacterComponent>(actor);
            const auto& pos = movement.Position;
            if (owner.GetOwner() == target && movement.SampleEpoch == owner.OwnershipEpoch &&
                character.IsPlayer() && !character.IsDead() && destination.Cell && destination.Cell == current.Cell &&
                destination.WorldSpaceId == current.WorldSpaceId && movement.ReceivedAt > target->GetCellChangedAt() &&
                Gardner::FreshDestination(GameServer::Get()->GetTick(), movement.ReceivedAt) &&
                Gardner::ValidPose(pos.x, pos.y, pos.z, 0.f, 0.f, 0.f))
            {
                response.CellId = destination.Cell;
                response.Position = pos;
                response.WorldSpaceId = destination.WorldSpaceId;
            }
        }
    }
    // An empty destination is an explicit refusal, never a move to the origin.
    acMessage.pPlayer->Send(response);
}

void OverlayService::OnPlayerHealthUpdate(const PacketEvent<RequestPlayerHealthUpdate>& acMessage) const noexcept
{
    if (!std::isfinite(acMessage.Packet.Percentage) || acMessage.Packet.Percentage < 0.f || acMessage.Packet.Percentage > 100.f)
        return;
    NotifyPlayerHealthUpdate notify{};
    notify.PlayerId = acMessage.pPlayer->GetId();
    notify.Percentage = acMessage.Packet.Percentage;

    GameServer::Get()->SendToParty(notify, acMessage.pPlayer->GetParty(), acMessage.GetSender());
}
