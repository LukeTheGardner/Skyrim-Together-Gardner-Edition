#include <TiltedOnlinePCH.h>

#include <OverlayRenderHandler.hpp>
#include <DInputHook.hpp>

#include <Services/OverlayClient.h>
#include <Services/QuestService.h>
#include <Services/HelpService.h>
#include <Gardner/SessionBoundary.h>
#include <Services/InventoryService.h>
#include <Services/PartyDropService.h>
#include <Services/ShelfService.h>
#include <Services/StepService.h>
#include <Services/MissionService.h>
#include <Services/TransportService.h>
#include <Gardner/LabPolicy.h>

#include <Messages/SendChatMessageRequest.h>
#include <Services/OverlayService.h>

#include <Events/SetTimeCommandEvent.h>

#include <World.h>

OverlayClient::OverlayClient(TransportService& aTransport, TiltedPhoques::OverlayRenderHandler* apHandler)
    : TiltedPhoques::OverlayClient(apHandler)
    , m_transport(aTransport)
{
}

OverlayClient::~OverlayClient() noexcept
{
}

bool OverlayClient::OnProcessMessageReceived(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefProcessId source_process, CefRefPtr<CefProcessMessage> message)
{
    if (message->GetName() == "ui-event")
    {
        auto pArguments = message->GetArgumentList();
        if (!pArguments || pArguments->GetSize() < 2)
            return false;
        auto eventName = pArguments->GetString(0).ToString();
        auto eventArgs = pArguments->GetList(1);
        if (!eventArgs)
            return false;

        // Message contents and connection arguments must not enter logs.
#ifndef PUBLIC_BUILD
        LOG(INFO) << "event=ui_event name=" << eventName;
#endif

        if (eventName == "connect")
            ProcessConnectMessage(eventArgs);
        else if (eventName == "disconnect")
            ProcessDisconnectMessage();
        else if (eventName == "revealPlayers")
            ProcessRevealPlayersMessage();
        else if (eventName == "sendMessage")
            ProcessChatMessage(eventArgs);
        else if (eventName == "setTime")
            ProcessSetTimeCommand(eventArgs);
        else if (eventName == "launchParty")
            World::Get().GetRunner().Queue([] { World::Get().GetPartyService().CreateParty(); });
        else if (eventName == "leaveParty")
            World::Get().GetRunner().Queue([] { World::Get().GetPartyService().LeaveParty(); });
        else if (eventName == "createPartyInvite")
        {
            uint32_t aPlayerId = eventArgs->GetInt(0);
            World::Get().GetRunner().Queue([aPlayerId] { World::Get().GetPartyService().CreateInvite(aPlayerId); });
        }
        else if (eventName == "acceptPartyInvite")
        {
            uint32_t aInviterId = eventArgs->GetInt(0);
            // push to main thread because the party service has to check validity of invite thread safely
            World::Get().GetRunner().Queue([aInviterId]() { World::Get().GetPartyService().AcceptInvite(aInviterId); });
        }
        else if (eventName == "kickPartyMember")
        {
            uint32_t aPlayerId = eventArgs->GetInt(0);
            World::Get().GetRunner().Queue([aPlayerId] { World::Get().GetPartyService().KickPartyMember(aPlayerId); });
        }
        else if (eventName == "changePartyLeader")
        {
            uint32_t aPlayerId = eventArgs->GetInt(0);
            World::Get().GetRunner().Queue([aPlayerId] { World::Get().GetPartyService().ChangePartyLeader(aPlayerId); });
        }
        else if (eventName == "teleportToPlayer")
            ProcessTeleportMessage(eventArgs);
        else if (eventName == "requestShelves")
            ProcessShelvesMessage(eventArgs);
        else if (eventName == "toggleDebugUI")
            ProcessToggleDebugUI();
        else if (eventName == "openPlayGuide")
            ProcessOpenPlayGuide();

        return true;
    }

    return false;
}

void OverlayClient::ProcessConnectMessage(CefRefPtr<CefListValue> aEventArgs)
{
    if (aEventArgs->GetSize() < 2 || !Gardner::IsLabDestination(aEventArgs->GetString(0).ToString(), aEventArgs->GetInt(1)))
        return;

    World::Get().GetRunner().Queue([] { World::Get().GetTransport().ConnectLab(); });
}

void OverlayClient::ProcessDisconnectMessage()
{
    World::Get().GetRunner().Queue([]() { World::Get().GetTransport().Leave(); });
}

void OverlayClient::ProcessRevealPlayersMessage()
{
    SetUIVisible(false);
    World::Get().GetRunner().Queue([]
    {
        if (World::Get().GetTransport().IsOnline())
            World::Get().GetMagicService().StartRevealingOtherPlayers();
    });
}

void OverlayClient::ProcessChatMessage(CefRefPtr<CefListValue> aEventArgs)
{
    if (aEventArgs->GetSize() < 2)
        return;
    std::string contents = aEventArgs->GetString(1).ToString();
    if (contents == "/map" || contents.starts_with("/map ") || contents == "/revive" ||
        contents == "/ride" || contents.starts_with("/ride ") || contents == "/barter" || contents.starts_with("/barter "))
    {
        const auto session = Gardner::g_boundary.Capture();
        World::Get().GetRunner().Queue([contents, session]
        {
            if (Gardner::g_boundary.Current(session))
                World::Get().ctx().at<QuestService>().HandleCommand(contents, session.Load);
        });
        return;
    }
    if (contents == "/take")
    {
        World::Get().GetRunner().Queue([] { World::Get().ctx().at<PartyDropService>().Take(true); });
        return;
    }
    if (contents == "/missions" || contents.starts_with("/missions "))
    {
        const auto session = Gardner::g_boundary.Capture();
        World::Get().GetRunner().Queue([contents, session]
        {
            if (Gardner::g_boundary.Current(session))
                World::Get().ctx().at<MissionService>().Command(contents);
        });
        return;
    }
    if (contents == "/stuck")
    {
        const auto session = Gardner::g_boundary.Capture();
        World::Get().GetRunner().Queue([session]
        {
            if (Gardner::g_boundary.Current(session))
                World::Get().ctx().at<HelpService>().Answer();
        });
        return;
    }
    if (contents == "/queststeps" || contents == "/questsanywhere")
    {
        World::Get().GetRunner().Queue([anywhere = contents == "/questsanywhere"]
        {
            auto& steps = World::Get().ctx().at<StepService>();
            anywhere ? steps.ToggleAnywhere() : steps.Toggle();
        });
        return;
    }
    if (contents == "/recoverdrop" || contents == "/trade")
    {
        World::Get().GetRunner().Queue([recover = contents == "/recoverdrop"]
        {
            auto& world = World::Get();
            if (recover && world.ctx().at<PartyDropService>().TakeBack())
                world.GetOverlayService().SendSystemMessage("Your item lies where you dropped it. If that was somewhere else, go back there.");
            else if (recover)
                world.ctx().at<InventoryService>().RecoverDrop();
            else
                world.GetOverlayService().SendSystemMessage("Use /barter invite for a confirmed exchange. For a gift, drop one plain item near a party member. They can press G or type /take near its marker, then pick it up at their feet. Anything else can go through an ordinary chest. A line tells you if your friend can't see what you put in. /recoverdrop puts your latest drop back into your bag.");
        });
        return;
    }
    if (contents == "/queststatus" || contents == "/encounters" || contents == "/syncstatus" || contents == "/networkstats" ||
        contents == "/invite" || contents == "/accept" || contents == "/coop" || contents.starts_with("/coop "))
    {
        const uint64_t load = QuestService::LoadGeneration();
        World::Get().GetRunner().Queue([contents, load] { World::Get().ctx().at<QuestService>().HandleCommand(contents, load); });
        return;
    }
    if (!contents.empty())
    {
        SendChatMessageRequest messageRequest;
        messageRequest.MessageType = static_cast<ChatMessageType>(aEventArgs->GetInt(0));
        messageRequest.ChatMessage = contents;

        World::Get().GetRunner().Queue([messageRequest] { World::Get().GetTransport().Send(messageRequest); });
    }
}

void OverlayClient::ProcessSetTimeCommand(CefRefPtr<CefListValue> aEventArgs)
{
    const uint8_t hours = static_cast<uint8_t>(aEventArgs->GetInt(0));
    const uint8_t minutes = static_cast<uint8_t>(aEventArgs->GetInt(1));
    World::Get().GetRunner().Queue([hours, minutes]
    {
        auto& world = World::Get();
        if (world.GetTransport().IsOnline())
            world.GetDispatcher().trigger(SetTimeCommandEvent(hours, minutes, world.GetTransport().GetLocalPlayerId()));
    });
}

void OverlayClient::ProcessTeleportMessage(CefRefPtr<CefListValue> aEventArgs)
{
    if (!aEventArgs->GetSize() || aEventArgs->GetInt(0) <= 0)
        return;
    const auto target = static_cast<uint32_t>(aEventArgs->GetInt(0));
    const auto session = Gardner::g_boundary.Capture();
    const auto sent = Gardner::Travel::Clock::now();
    World::Get().GetRunner().Queue([target, session, sent]
    {
        if (Gardner::g_boundary.Current(session) && Gardner::Travel::Clock::now() - sent < std::chrono::seconds(1))
            World::Get().GetOverlayService().RequestTeleport(target);
    });
}

void OverlayClient::ProcessShelvesMessage(CefRefPtr<CefListValue> aEventArgs)
{
    if (!aEventArgs->GetSize() || aEventArgs->GetInt(0) <= 0)
        return;
    World::Get().GetRunner().Queue([target = static_cast<uint32_t>(aEventArgs->GetInt(0)), session = Gardner::g_boundary.Capture()]
    {
        if (Gardner::g_boundary.Current(session))
            World::Get().ctx().at<ShelfService>().Ask(target);
    });
}

void OverlayClient::ProcessToggleDebugUI()
{
    World::Get().GetDebugService().m_showDebugStuff = !World::Get().GetDebugService().m_showDebugStuff;
}

void OverlayClient::ProcessOpenPlayGuide()
{
    ShellExecuteW(nullptr, L"open", LR"(https://wiki.tiltedphoques.com/tilted-online/general-information/playguide)", nullptr, nullptr, SW_SHOWNORMAL);
}

void OverlayClient::SetUIVisible(bool aVisible) noexcept
{
    auto pRenderer = GetOverlayRenderHandler();
    if (!pRenderer)
        return;

    TiltedPhoques::DInputHook::Get().SetEnabled(aVisible);
    World::Get().GetOverlayService().SetActive(aVisible);
    pRenderer->SetCursorVisible(aVisible);
}
