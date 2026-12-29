#include <TiltedOnlinePCH.h>
#include <Services/PlaytestService.h>
#include <Services/ImguiService.h>
#include <Services/OverlayService.h>
#include <Services/TransportService.h>
#include <World.h>
#include <BSGraphics/BSGraphicsRenderer.h>
#include <Games/Skyrim/Interface/UI.h>
#include <Forms/TESObjectCELL.h>
#include <PlayerCharacter.h>
#include <DInputHook.hpp>
#include <Messages/NotifyActorValueChanges.h>
#include <Messages/NotifyDeathStateChange.h>
#include <Messages/NotifyHealthChangeBroadcast.h>
#include <Messages/NotifyInventoryChanges.h>
#include <Messages/NotifyOwnershipTransfer.h>
#include <Messages/NotifyTeleport.h>
#include <Messages/CharacterSpawnRequest.h>
#include <Events/HitEvent.h>
#include <Forms/ActorValueInfo.h>
#include <imgui.h>

namespace
{
PlaytestService* s_notes{};

bool NoteKeyDown(int aKey) noexcept
{
    return (GetAsyncKeyState(aKey) & 0x8000) != 0;
}

std::string NoteText(std::wstring_view aText) noexcept
{
    char bytes[Gardner::Playtest::Editor::Limit * 4]{};
    if (aText.empty())
        return {};
    const int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, aText.data(), static_cast<int>(aText.size()),
                                           bytes, static_cast<int>(sizeof(bytes)), nullptr, nullptr);
    return std::string(bytes, static_cast<size_t>(length));
}
}

void PlaytestService::Install(World& aWorld, entt::dispatcher& aDispatcher) noexcept
{
#ifdef TP_SKYRIM_1_6_1170
    const char* pReport = std::getenv("GARDNER_NOTE_ID");
    if (!pReport || !Gardner::Playtest::Allowed(Gardner::SelectedSession().Mode,
        std::getenv("GARDNER_PLAYER_HOME") || std::getenv("GARDNER_PLAYER_GAME"), pReport))
        return;
    auto& service = aWorld.ctx().emplace<PlaytestService>(aWorld, aDispatcher);
    service.m_stem = pReport;
    s_notes = &service;
    TiltedPhoques::DInputHook::Get().OnFirstSlot = &PlaytestService::Start;
#endif
}

PlaytestService::PlaytestService(World& aWorld, entt::dispatcher& aDispatcher)
    : m_world(aWorld)
{
    m_draw = m_world.ctx().at<ImguiService>().OnDraw.connect<&PlaytestService::Draw>(this);
    m_posture = aDispatcher.sink<NotifyActorValueChanges>().connect<&PlaytestService::OnPosture>(this);
    m_death = aDispatcher.sink<NotifyDeathStateChange>().connect<&PlaytestService::OnDeath>(this);
    m_impact = aDispatcher.sink<NotifyHealthChangeBroadcast>().connect<&PlaytestService::OnImpact>(this);
    m_inventory = aDispatcher.sink<NotifyInventoryChanges>().connect<&PlaytestService::OnInventory>(this);
    m_transfer = aDispatcher.sink<NotifyOwnershipTransfer>().connect<&PlaytestService::OnTransfer>(this);
    m_teleport = aDispatcher.sink<NotifyTeleport>().connect<&PlaytestService::OnTeleport>(this);
    m_spawn = aDispatcher.sink<CharacterSpawnRequest>().connect<&PlaytestService::OnSpawn>(this);
    m_hit = aDispatcher.sink<HitEvent>().connect<&PlaytestService::OnHit>(this);
}

PlaytestService::~PlaytestService() noexcept
{
    s_notes = nullptr;
    if (m_file != INVALID_HANDLE_VALUE)
        CloseHandle(m_file);
}

void PlaytestService::Record(const char* apKind, uint32_t aServer, uint32_t aEpoch, uint32_t aRelated, float aValue) noexcept
{
    if (std::isfinite(aValue))
        m_recent.Push(Gardner::g_boundary.Capture(), {GetTickCount64(), apKind, aServer, aEpoch, aRelated, aValue});
}

void PlaytestService::OnPosture(const NotifyActorValueChanges& a) noexcept
{
    const auto health = a.Values.find(ActorValueInfo::kHealth);
    if (a.Condition != Gardner::NpcCondition::Unknown && health != a.Values.end())
        Record(a.Condition == Gardner::NpcCondition::Down ? "down" : "standing", a.Id, a.OwnershipEpoch, 0, health->second);
}

void PlaytestService::OnDeath(const NotifyDeathStateChange& a) noexcept
{
    Record(a.IsDead ? "death" : "alive", a.Id, a.OwnershipEpoch);
}

void PlaytestService::OnImpact(const NotifyHealthChangeBroadcast& a) noexcept
{
    Record(a.DirectPlayerHit ? "player_hit" : "health_delta", a.Id, a.OwnershipEpoch, a.AttackerPlayerId, a.DeltaHealth);
}

void PlaytestService::OnInventory(const NotifyInventoryChanges& a) noexcept
{
    Record(a.Conflict ? "inventory_conflict" : "inventory_delta", a.ServerId, a.OwnershipEpoch,
           a.Item.BaseId.ModId ? 0u : a.Item.BaseId.BaseId, static_cast<float>(a.Item.Count));
}

void PlaytestService::OnTransfer(const NotifyOwnershipTransfer& a) noexcept
{
    Record("owner", a.ServerId, a.OwnershipEpoch, a.OwnerPlayerId);
}

void PlaytestService::OnTeleport(const NotifyTeleport& a) noexcept
{
    Record(a.CellId ? "travel_reply" : "travel_refused", 0, 0, a.CellId.BaseId);
}

void PlaytestService::OnSpawn(const CharacterSpawnRequest& a) noexcept
{
    if (!a.IsPlayer)
        Record(a.IsDead ? "spawn_dead" : "spawn", a.ServerId, a.OwnershipEpoch, a.FormId.ModId ? 0u : a.FormId.BaseId);
}

void PlaytestService::OnHit(const HitEvent& a) noexcept
{
    // Local Skyrim references for this event only. Do not treat a contact as damage.
    Record("local_contact", a.HitteeId, 0, a.HitterId);
}

bool PlaytestService::Ready() const noexcept
{
    const auto& overlay = m_world.GetOverlayService();
    auto* window = BSGraphics::GetMainWindow();
    if (!window || !window->IsForeground() || overlay.GetActive() || !overlay.GetInGame())
        return false;
    auto* ui = UI::Get();
    auto* player = PlayerCharacter::Get();
    if (!ui || !player || !player->parentCell || !player->parentCell->IsAttached() || player->IsStillLoading())
        return false;

    // Cached menu names keep the host's ordinary per-frame check inexpensive.
    static const BSFixedString menus[]{
        BSFixedString("Loading Menu"), BSFixedString("Main Menu"), BSFixedString("Console"),
        BSFixedString("FavoritesMenu"), BSFixedString("ContainerMenu"), BSFixedString("InventoryMenu"),
        BSFixedString("Journal Menu"), BSFixedString("MessageBoxMenu"), BSFixedString("TweenMenu"),
        BSFixedString("MapMenu"), BSFixedString("MagicMenu"), BSFixedString("StatsMenu"),
        BSFixedString("Crafting Menu"), BSFixedString("BarterMenu"), BSFixedString("GiftMenu"),
        BSFixedString("Book Menu"), BSFixedString("Dialogue Menu"), BSFixedString("RaceSex Menu"),
        BSFixedString("Training Menu"), BSFixedString("Lockpicking Menu"), BSFixedString("Sleep/Wait Menu"),
        BSFixedString("Tutorial Menu"), BSFixedString("TextEntry Menu"), BSFixedString("Mod Manager Menu")};
    for (const auto& menu : menus)
        if (ui->GetMenuOpen(menu))
            return false;
    return true;
}

// Called only for the top-row slot in the game's own keyboard path. No
// registry traversal or game pointers cross from this callback to the tick.
bool PlaytestService::Start() noexcept
{
    if (!s_notes)
        return false;
    auto& self = *s_notes;
    const uint64_t now = GetTickCount64();
    {
        std::scoped_lock lock(self.m_lock);
        if (self.m_prompt.Id)
            return true;
        if (!self.m_readyAt || now - self.m_readyAt > 500 || !self.m_lastDraw || now - self.m_lastDraw > 500 ||
            self.m_blockHeld || NoteKeyDown(VK_SHIFT) || NoteKeyDown(VK_CONTROL) || NoteKeyDown(VK_MENU) ||
            NoteKeyDown(VK_LWIN) || NoteKeyDown(VK_RWIN) || NoteKeyDown(VK_F2))
            return false;
        auto& prompt = self.m_prompt;
        prompt.Id = ++self.m_serial;
        prompt.Pending = true;
        prompt.Tick = now;
        prompt.Session = Gardner::g_boundary.Capture();
        GetSystemTime(&prompt.Time);
        self.m_blockHeld = true;
        self.m_readyAt = 0;
    }
    TiltedPhoques::DInputHook::Get().SetEnabled(true);
    return true;
}

bool PlaytestService::Writing() noexcept
{
    if (!s_notes)
        return false;
    std::scoped_lock lock(s_notes->m_lock);
    return s_notes->m_prompt.Id != 0;
}

// Only the private, focused editor receives text. No clipboard, CEF, chat
// event, key logging or global Windows hotkey is involved.
bool PlaytestService::Handle(HWND aWindow, UINT aMessage, WPARAM aKey, LPARAM aParam) noexcept
{
    if (!s_notes)
        return false;
    std::scoped_lock lock(s_notes->m_lock);
    auto& prompt = s_notes->m_prompt;
    if (!prompt.Id)
        return false;
    if (aMessage == WM_KILLFOCUS || (aMessage == WM_ACTIVATEAPP && !aKey))
    {
        if (prompt.Done == Finish::None)
            prompt.Done = Finish::Skip;
        return false;
    }
    if (aMessage == WM_INPUT)
        return true;
    if (aMessage != WM_KEYDOWN && aMessage != WM_KEYUP && aMessage != WM_CHAR && aMessage != WM_DEADCHAR)
        return false;
    if (prompt.Done != Finish::None || GetForegroundWindow() != aWindow)
        return true;
    auto& edit = prompt.Edit;
    if (aMessage == WM_KEYUP && aKey == '1')
        edit.InitialOne = false;
    if (aMessage == WM_KEYDOWN || (aMessage == WM_CHAR && (aKey == VK_ESCAPE || aKey == VK_RETURN)))
    {
        switch (aKey)
        {
        case VK_ESCAPE:
        case VK_RETURN:
            if (!(aParam & (1LL << 30)))
            {
                prompt.Done = aKey == VK_RETURN ? Finish::Save : Finish::Skip;
                prompt.DoneAt = GetTickCount64();
            }
            break;
        case VK_BACK: edit.Backspace(); break;
        case VK_DELETE: edit.Delete(); break;
        case VK_HOME: edit.Cursor = 0; break;
        case VK_END: edit.Cursor = edit.Text.size(); break;
        case VK_LEFT: if (edit.Cursor) --edit.Cursor; break;
        case VK_RIGHT: if (edit.Cursor < edit.Text.size()) ++edit.Cursor; break;
        }
    }
    if (aMessage == WM_CHAR && aKey >= 32 && aKey <= 0xffff && !NoteKeyDown(VK_CONTROL))
    {
        wchar_t ch = static_cast<wchar_t>(aKey);
        if (!IsWindowUnicode(aWindow))
        {
            const char byte = static_cast<char>(aKey);
            if (MultiByteToWideChar(CP_ACP, MB_ERR_INVALID_CHARS, &byte, 1, &ch, 1) != 1)
                return true;
        }
        edit.Insert(ch, ((aParam >> 16) & 0xff) == 2);
    }
    return true;
}

void PlaytestService::Update() noexcept
{
    if (s_notes)
        s_notes->Tick();
}

void PlaytestService::End(const char* apResult) noexcept
{
    {
        std::scoped_lock lock(m_lock);
        m_toast = fmt::format("Playtest #{}   {}", m_prompt.Id, apResult);
        m_toastUntil = GetTickCount64() + 2800;
        m_prompt = {};
        m_blockHeld = true;
        m_readyAt = 0;
    }
    if (!m_world.GetOverlayService().GetActive())
        TiltedPhoques::DInputHook::Get().SetEnabled(false);
}

void PlaytestService::Tick() noexcept
{
    const bool ready = Ready();
    const uint64_t now = GetTickCount64();
    Prompt prompt;
    bool stale{};
    {
        std::scoped_lock lock(m_lock);
        if (!m_prompt.Id)
        {
            m_readyAt = ready && !m_failed ? now : 0;
            if (!ready)
                m_blockHeld = true;
            else if (m_blockHeld && !NoteKeyDown('1'))
                m_blockHeld = false;
            return;
        }
        if (ready && !NoteKeyDown('1'))
            m_prompt.Edit.InitialOne = false;
        stale = (now > m_lastDraw && now - m_lastDraw > 1500) ||
                (now > m_prompt.Tick && now - m_prompt.Tick > 90000);
        prompt = m_prompt;
        if (!m_prompt.Pending && ready && !stale && prompt.Done == Finish::None &&
            Gardner::g_boundary.Current(prompt.Session))
            return;
    }
    const bool current = Gardner::g_boundary.Current(prompt.Session);
    if (prompt.Pending)
    {
        if (!current || !ready || !Snapshot(prompt))
            return End(m_failed ? "Could not write local note" : "Skipped during a game transition");
        std::scoped_lock lock(m_lock);
        m_prompt.Pending = false;
        m_prompt.Saved = true;
        prompt = m_prompt;
    }
    if (!ready || !current || stale)
        return End("Snapshot kept");
    if (prompt.Done == Finish::None)
        return;
    // Drain Enter/Escape before handing control back to gameplay.
    if (now >= prompt.DoneAt && now - prompt.DoneAt < 600 && (NoteKeyDown(VK_RETURN) || NoteKeyDown(VK_ESCAPE)))
        return;
    if (prompt.Done == Finish::Save && !prompt.Edit.Text.empty())
    {
        const std::string note = NoteText(prompt.Edit.Text);
        if (Gardner::Playtest::PrivateCode(note))
        {
            std::scoped_lock lock(m_lock);
            m_prompt.Private = true;
            m_prompt.Done = Finish::None;
            return;
        }
        if (!note.empty() && note.find_first_not_of(' ') != std::string::npos)
        {
            const bool stored = Append(fmt::format(R"({{"type":"note","id":{},"text":{}}})",
                                                   prompt.Id, Gardner::Playtest::Quote(note)));
            return End(stored ? "Note saved locally" : "Snapshot kept, text could not be saved");
        }
    }
    End("Snapshot kept");
}

void PlaytestService::Draw() noexcept
{
    const auto viewport = ImGui::GetIO().DisplaySize;
    if (viewport.x < 460.f || viewport.y < 240.f)
        return;
    Prompt prompt;
    std::string toast;
    const uint64_t now = GetTickCount64();
    {
        std::scoped_lock lock(m_lock);
        m_lastDraw = now;
        if (m_prompt.Id)
            prompt = m_prompt;
        else if (now < m_toastUntil)
            toast = m_toast;
        else
            return;
    }
    const float scale = std::clamp(viewport.y / 900.f, .85f, 2.1f);
    const float width = std::min(650.f * scale, viewport.x - 32.f);
    const float x = (viewport.x - width) * .5f;
    const float y = std::min(viewport.y * .69f, viewport.y - scale * 175.f);
    const float inset = 19.f * scale;
    const auto ink = IM_COL32(248, 245, 234, 255);
    const auto aqua = IM_COL32(141, 226, 207, 255);
    const auto silver = IM_COL32(200, 210, 220, 255);
    const auto gold = IM_COL32(245, 205, 141, 255);
    auto* draw = ImGui::GetForegroundDrawList();
    auto* font = ImGui::GetFont();
    const auto length = [&](float size, const std::string& s)
    {
        return font->CalcTextSizeA(size * scale, FLT_MAX, 0.f, s.c_str()).x;
    };
    const auto text = [&](float left, float top, float size, ImU32 color, const std::string& s)
    {
        draw->AddText(font, size * scale, {left, y + top * scale}, color, s.c_str());
    };
    const float height = (prompt.Id ? 141.f : 47.f) * scale;
    draw->AddRectFilled({x, y}, {x + width, y + height}, IM_COL32(11, 19, 26, 246), 5.f * scale);
    draw->AddRect({x, y}, {x + width, y + height}, IM_COL32(119, 145, 154, 210), 5.f * scale);
    draw->AddRectFilled({x + 1.f, y + 3.f}, {x + 4.f * scale, y + height - 3.f}, aqua);
    if (!prompt.Id)
    {
        text(x + inset, 14.f, 18.f, ink, toast);
        return;
    }
    const auto title = fmt::format("PRIVATE NOTE   /   #{:02}", prompt.Id);
    const std::string status = prompt.Saved ? "Snapshot saved" : "Capturing...";
    text(x + inset, 14.f, 18.f, aqua, title);
    text(x + width - inset - length(16.f, status), 15.f, 16.f, silver, status);
    const float left = x + inset, right = x + width - inset;
    draw->AddRectFilled({left, y + 43.f * scale}, {right, y + 86.f * scale}, IM_COL32(27, 40, 51, 255), 3.f);
    const auto line = NoteText(prompt.Edit.Text);
    const float caret = length(21.f, NoteText(std::wstring_view(prompt.Edit.Text).substr(0, prompt.Edit.Cursor)));
    const float origin = left + 12.f * scale - std::max(0.f, caret - (right - left - 27.f * scale));
    draw->PushClipRect({left + 5.f, y + 43.f * scale}, {right - 5.f, y + 86.f * scale}, true);
    if (line.empty())
        text(origin + 3.f, 54.f, 21.f, IM_COL32(151, 171, 184, 255), "What did you see?");
    else
        text(origin, 54.f, 21.f, ink, line);
    if ((now - prompt.Tick) % 1000 < 610)
        draw->AddLine({origin + caret, y + 53.f * scale}, {origin + caret, y + 76.f * scale}, aqua, 1.7f * scale);
    draw->PopClipRect();
    text(left, 96.f, 16.f, ink, "Enter   Save note      Esc   Keep snapshot only");
    const auto count = fmt::format("{} / {}", prompt.Edit.Text.size(), Gardner::Playtest::Editor::Limit);
    text(right - length(15.f, count), 96.f, 15.f, silver, count);
    text(left, 117.f, 15.f, gold, prompt.Private ? "Remove the invite, code or address before saving." :
                                                  "Game is live. Only you can see this.");
}
