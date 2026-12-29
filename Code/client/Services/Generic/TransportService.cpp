
#include <BuildInfo.h>
#include <Gardner/Edition.h>
#include <Services/TransportService.h>

#include <Events/ConnectedEvent.h>
#include <Events/ConnectionErrorEvent.h>
#include <Events/DisconnectedEvent.h>
#include <Events/UpdateEvent.h>

#include <Games/References.h>
#include <Games/TES.h>
#include <Forms/TESWorldSpace.h>
#include <Forms/TESObjectCELL.h>

#include <TimeManager.h>

#include <Forms/TESNPC.h>
#include <TiltedOnlinePCH.h>
#include <World.h>

#include <Messages/AuthenticationRequest.h>
#include <Messages/ServerMessageFactory.h>
#include <Messages/NotifySettingsChange.h>
#include <Packet.hpp>
#include <steam/isteamnetworkingutils.h>

#include <ScriptExtender.h>
#include <Gardner/LabPolicy.h>
#include <Gardner/FamilySession.h>
#include <Gardner/PluginTable.h>
#include <Interface/UI.h>

#include <random>

// #include <imgui_internal.h>

static constexpr wchar_t kMO2DllName[] = L"usvfs_x64.dll";

using TiltedPhoques::Packet;

TransportService::TransportService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
    , m_dispatcher(aDispatcher)
{
    m_updateConnection = m_dispatcher.sink<UpdateEvent>().connect<&TransportService::HandleUpdate>(this);
    m_settingsChangeConnection = m_dispatcher.sink<NotifySettingsChange>().connect<&TransportService::HandleNotifySettingsChange>(this);
    m_connectedConnection = m_dispatcher.sink<ConnectedEvent>().connect<&TransportService::HandleConnected>(this);
    m_disconnectedConnection = m_dispatcher.sink<DisconnectedEvent>().connect<&TransportService::HandleDisconnected>(this);

    m_connected = false;

    auto handlerGenerator = [this](auto& x)
    {
        using T = typename std::remove_reference_t<decltype(x)>::Type;

        m_messageHandlers[T::Opcode] = [this](UniquePtr<ServerMessage>& apMessage)
        {
            const auto pRealMessage = TiltedPhoques::CastUnique<T>(std::move(apMessage));
            m_dispatcher.trigger(*pRealMessage);
        };

        return false;
    };

    ServerMessageFactory::Visit(handlerGenerator);

    // Override authentication response
    m_messageHandlers[AuthenticationResponse::Opcode] = [this](UniquePtr<ServerMessage>& apMessage)
    {
        const auto pRealMessage = TiltedPhoques::CastUnique<AuthenticationResponse>(std::move(apMessage));
        HandleAuthenticationResponse(*pRealMessage);
    };
}

bool TransportService::ConnectLab() noexcept
{
    const auto load = Gardner::g_boundary.Load();
    if (HasLink() || !m_world.PreparedFor(load))
        return false;
    auto* pUi = UI::Get();
    auto* pPlayer = PlayerCharacter::Get();
    if (!pUi || pUi->GetMenuOpen(BSFixedString("Loading Menu")) || pUi->GetMenuOpen(BSFixedString("Main Menu")) ||
        !pPlayer || !pPlayer->parentCell || pPlayer->IsStillLoading())
        return false;

    SteamNetworkingIPAddr addr{};
    const auto& session = Gardner::SelectedSession();
    if (session.Mode == Gardner::SessionMode::Invalid)
        return false;
    addr.SetIPv4(session.Address, session.Port());
    m_linkLoad = load;
    m_full = false;
    SteamNetworkingUtils()->SetGlobalConfigValueInt32(k_ESteamNetworkingConfig_SendBufferSize, Gardner::kLongestLine);
    Gardner::g_boundary.ChangeLink();
    m_connecting = SameLoad() && Client::Connect(addr);
    return m_connecting;
}

bool TransportService::Send(const ClientMessage& acMessage, const TiltedPhoques::EPacketFlags aPacketFlags) const noexcept
{
    static thread_local ScratchAllocator s_allocator(1 << 18);

    struct ScopedReset
    {
        ~ScopedReset() { s_allocator.Reset(); }
    } allocatorGuard;

    const bool login = acMessage.GetOpcode() == AuthenticationRequest::Opcode;
    if (SameLoad() && (login ? m_connecting.load() : IsOnline()) && Client::IsConnected())
    {
        const auto status = GetConnectionStatus();
        const int64_t waiting = int64_t{status.m_cbPendingReliable} + status.m_cbPendingUnreliable;
        if (aPacketFlags != TiltedPhoques::kReliable)
        {
            static thread_local std::minstd_rand s_lots;
            if (Gardner::LineIsBehind(waiting, status.m_nSendRateBytesPerSecond, s_lots()))
                return false;
        }

        ScopedAllocator _{s_allocator};

        Buffer buffer(1 << 16);
        Buffer::Writer writer(&buffer);
        writer.WriteBits(0, 8); // Write first byte as packet needs it

        acMessage.Serialize(writer);
        TiltedPhoques::PacketView packet(reinterpret_cast<char*>(buffer.GetWriteData()), writer.Size());

        if (!SameLoad())
            return false;
        // The network layer drops what does not fit without a word. Whoever sent it has to know, or it would never come again.
        if (!Gardner::LineHasRoom(waiting, packet.GetSize()))
        {
            spdlog::error("No room for message {} with {} bytes, {} are still waiting", static_cast<uint32_t>(acMessage.GetOpcode()), packet.GetSize(), waiting);
            return false;
        }
        Client::Send(&packet, aPacketFlags);

        return true;
    }

    return false;
}

void TransportService::OnConsume(const void* apData, uint32_t aSize)
{
    if (!HasLink() || !SameLoad())
        return;
    ServerMessageFactory factory;
    TiltedPhoques::ViewBuffer buf((uint8_t*)apData, aSize);
    Buffer::Reader reader(&buf);

    auto pMessage = factory.Extract(reader);
    if (!pMessage)
    {
        spdlog::error("Couldn't parse packet from server");
        return;
    }

    if (!SameLoad() || (pMessage->GetOpcode() == AuthenticationResponse::Opcode ? !m_connecting.load() : !IsOnline()))
        return;
    m_messageHandlers[pMessage->GetOpcode()](pMessage);
}

void TransportService::OnConnected()
{
    if (!m_connecting || !SameLoad())
    {
        Close(false);
        return;
    }
    AuthenticationRequest request{};
    request.Version = BUILD_COMMIT;
    request.Token = Gardner::SelectedSession().Pass.data();
    request.SKSEActive = IsScriptExtenderLoaded();
    request.MO2Active = GetModuleHandleW(kMO2DllName);

    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    auto* const cpModManager = ModManager::Get();
    if (!pPlayer || !pPlayer->parentCell || !cpModManager)
    {
        Close();
        return;
    }

    // Private loopback tests never send credentials or presence IDs.
    auto* pNpc = Cast<TESNPC>(pPlayer->baseForm);
    if (pNpc)
    {
        request.Username = pNpc->fullName.value.AsAscii();
    }
    else
    {
        request.Username = "Some dragon boi";
    }

    for (auto* pMod : cpModManager->mods)
    {
        if (!pMod || !pMod->IsLoaded())
            continue;

        auto& entry = request.UserMods.ModList.emplace_back();
        entry.Id = pMod->GetId();
        entry.IsLite = pMod->IsLite();
        entry.Filename = pMod->filename;
    }

    // No server mapping exists during login. The first authenticated cell event supplies the location.
    if (!Gardner::ValidManifest(request.UserMods))
    {
        spdlog::error("Private login requires a valid load order with Skyrim.esm as the base master.");
        ConnectionErrorEvent error{};
        error.ErrorDetail = "{\"error\":\"mods_mismatch\",\"data\":{\"mods\":[]}}";
        m_dispatcher.trigger(error);
        Close(false);
        return;
    }

    request.Level = pPlayer->GetLevel();

    auto* pGameTime = TimeData::Get();
    if (!pGameTime || !pGameTime->TimeScale || !pGameTime->GameHour || !pGameTime->GameYear || !pGameTime->GameMonth || !pGameTime->GameDay)
    {
        Close(false);
        return;
    }
    request.PlayerTime.TimeScale = pGameTime->TimeScale->f;
    request.PlayerTime.Time = pGameTime->GameHour->f;
    request.PlayerTime.Year = pGameTime->GameYear->f;
    request.PlayerTime.Month = pGameTime->GameMonth->f;
    request.PlayerTime.Day = pGameTime->GameDay->f;

    if (!Send(request))
        Close(false);
}

void TransportService::OnDisconnected(EDisconnectReason aReason)
{
    const bool online = m_connected.exchange(false);
    const bool connecting = m_connecting.exchange(false);
    if (!online && !connecting)
        return;
    const bool changed = !SameLoad();
    Gardner::g_boundary.ChangeLink();
    spdlog::warn("Disconnected from server {}, save changed: {}", aReason, changed);
    // Closing it here has a reason that a new attempt would not change, except for a server that is still full.
    const auto now = static_cast<uint64_t>(m_lastPollTime);
    bool again = false;
    if (changed || (aReason == kAborted && !m_full))
        m_reconnect.Stop();
    else if (online)
        again = m_reconnect.Lost(now);
    else
        again = m_reconnect.Failed(now);
    m_dispatcher.trigger(DisconnectedEvent{online, changed, static_cast<uint64_t>(m_steadyTick.Value), again});
    if (online && !changed)
        m_world.ResetReplication();
}

void TransportService::OnUpdate()
{
}

void TransportService::Leave() noexcept
{
    const bool waits = m_reconnect.Active() && !HasLink();
    m_reconnect.Stop();
    m_full = false;
    if (waits)
        m_dispatcher.trigger(DisconnectedEvent{});
    else
        Close();
}

void TransportService::TryAgain() noexcept
{
    if (HasLink() || !m_reconnect.Active())
        return;
    if (!SameLoad())
    {
        m_reconnect.Stop();
        m_dispatcher.trigger(DisconnectedEvent{false, true});
        return;
    }
    const auto now = static_cast<uint64_t>(m_lastPollTime);
    if (!m_reconnect.Due(now) || ConnectLab() || m_reconnect.Failed(now))
        return;
    m_dispatcher.trigger(DisconnectedEvent{});
}

double TransportService::GetMessageReceiveTime() const noexcept
{
    return static_cast<double>(GetCurrentMessageReceiveTime()) / 1000.0;
}

uint64_t TransportService::GetTick() const noexcept
{
    return static_cast<uint64_t>(m_steadyTick.Read(m_lastPollTime, GetClock().GetCurrentTick()));
}

void TransportService::HandleUpdate(const UpdateEvent& acEvent) noexcept
{
    if (HasLink() && !SameLoad())
    {
        Close(false);
        return;
    }
    // Taken before polling, so that every message that arrived before this time gets handled by this update
    m_lastPollTime = static_cast<double>(SteamNetworkingUtils()->GetLocalTimestamp()) / 1000.0;

    Update();
    m_steadyTick.Keep(m_lastPollTime, GetClock().GetCurrentTick());
    TryAgain();
}

void TransportService::HandleConnected(const ConnectedEvent& acEvent) noexcept
{
    m_localPlayerId = acEvent.PlayerId;
}

void TransportService::HandleDisconnected(const DisconnectedEvent& acEvent) noexcept
{
    m_localPlayerId = NULL;
}

void TransportService::HandleAuthenticationResponse(const AuthenticationResponse& acMessage) noexcept
{
    using AR = AuthenticationResponse::ResponseType;
    if (acMessage.Type == AR::kAccepted)
    {
        m_dispatcher.trigger(acMessage.UserMods);
        if (!m_world.GetModSystem().Ready() || !SameLoad())
        {
            ConnectionErrorEvent error{};
            error.ErrorDetail = "{\"error\":\"mods_mismatch\",\"data\":{\"mods\":[]}}";
            m_dispatcher.trigger(error);
            Close(false);
            return;
        }
        m_connected = true;
        m_connecting = false;
        m_reconnect.Online(static_cast<uint64_t>(m_lastPollTime));
        m_localPlayerId = acMessage.PlayerId;
        Gardner::g_boundary.ChangeLink();

        m_world.SetServerSettings(acMessage.Settings);

        m_dispatcher.trigger(acMessage.Settings);
        m_dispatcher.trigger(ConnectedEvent(acMessage.PlayerId));
        return; // quit the function here.
    }

    m_full = acMessage.Type == AR::kServerFull && m_reconnect.Active();
    if (m_full)
    {
        Close(false);
        return;
    }

    // error finding

    TiltedPhoques::String ErrorInfo;

    ErrorInfo = "{";

    switch (acMessage.Type)
    {
    case AR::kWrongVersion:
        ErrorInfo += "\"error\": \"wrong_version\", \"data\": {";
        ErrorInfo += fmt::format("\"expectedVersion\": \"{}\", \"version\": \"{}\"", acMessage.Version, Gardner::kEdition);
        ErrorInfo += "}";
        break;
    case AR::kModsMismatch:
    {
        ErrorInfo += "\"error\": \"mods_mismatch\", \"data\": {\"mods\": [";
        bool first = true;
        for (const auto& m : acMessage.UserMods.ModList)
        {
            if (!first)
                ErrorInfo += ",";
            ErrorInfo += fmt::format("[\"{}\",\"{}\"]", m.Filename.c_str(), m.Id);
            first = false;
        }
        ErrorInfo += "]}";
        break;
    }
    case AR::kClientModsDisallowed:
    {
        ErrorInfo += "\"error\": \"client_mods_disallowed\", \"data\": { \"mods\": [";
        if (acMessage.SKSEActive)
            ErrorInfo += "\"SKSE\"";
        if (acMessage.MO2Active)
            if (acMessage.SKSEActive)
                ErrorInfo += ",";
        ErrorInfo += "\"MO2\"";
        ErrorInfo += "]}";
        break;
    }
    case AR::kWrongPassword:
    {
        ErrorInfo += "\"error\": \"wrong_password\"";
        break;
    }
    case AR::kServerFull:
    {
        ErrorInfo += "\"error\": \"server_full\"";
        break;
    }
    default: ErrorInfo += "\"error\": \"no_reason\""; break;
    }

    ErrorInfo += "}";

    ConnectionErrorEvent errorEvent;
    if (!ErrorInfo.empty())
    {
        spdlog::error(ErrorInfo.c_str());
        errorEvent.ErrorDetail = std::move(ErrorInfo);
    }

    m_dispatcher.trigger(errorEvent);
    Close(false);
}

void TransportService::HandleNotifySettingsChange(const NotifySettingsChange& acMessage) noexcept
{
    m_world.SetServerSettings(acMessage.Settings);
    m_dispatcher.trigger(acMessage.Settings);
}
