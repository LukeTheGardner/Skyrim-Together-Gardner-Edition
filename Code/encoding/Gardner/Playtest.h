#pragma once

#include <Gardner/FamilySession.h>
#include <Gardner/SessionBoundary.h>
#include <array>
#include <string>
#include <string_view>

namespace Gardner::Playtest
{
// alpha.py supplies a report stem, never a path. The player kit and
// controller rehearsals cannot arm the editor even with an inherited stem.
constexpr bool Allowed(SessionMode aRole, bool aPlayerKit, std::string_view aReport) noexcept
{
    if (aRole != SessionMode::Host || aPlayerKit || aReport.size() != 27 ||
        !aReport.starts_with("play-") || aReport[13] != '-' || aReport[20] != '-')
        return false;
    for (size_t i = 5; i < aReport.size(); ++i)
    {
        const char c = aReport[i];
        if (i == 13 || i == 20 || (c >= '0' && c <= '9') || (i > 20 && c >= 'a' && c <= 'f'))
            continue;
        return false;
    }
    return true;
}

// Keep the note in its own text field. Never interpret a slash command or
// interpolate the user's words into a log format, command line or chat.
inline std::string Quote(std::string_view aText) noexcept
{
    std::string out{"\""};
    for (unsigned char c : aText)
    {
        if (c < 32 || c == 127)
            continue;
        if (c == '"' || c == '\\')
            out += '\\';
        out += static_cast<char>(c);
    }
    out += '"';
    return out;
}

inline bool PrivateCode(std::string_view aText) noexcept
{
    size_t hex = 0, dots = 0, digits = 0;
    constexpr std::string_view invite{"gardner/"};
    size_t prefix = 0;
    for (char c : aText)
    {
        const bool number = c >= '0' && c <= '9';
        const char lower = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
        prefix = lower == invite[prefix] ? prefix + 1 : (lower == invite.front() ? 1 : 0);
        hex = number || (lower >= 'a' && lower <= 'f') ? hex + 1 : 0;
        if (prefix == invite.size() || hex >= 32)
            return true;
        if (number)
        {
            ++digits;
            if (dots == 3)
                return true;
        }
        else if (c == '.' && digits && digits <= 3)
        {
            ++dots;
            digits = 0;
        }
        else
            dots = digits = 0;
    }
    return false;
}

struct Editor
{
    static constexpr size_t Limit = 240;
    std::wstring Text;
    size_t Cursor{};
    bool InitialOne{true};

    bool Insert(wchar_t aChar, bool aFromTopRow) noexcept
    {
        if (aChar < 32 || aChar == 127 || (aChar >= 0xd800 && aChar <= 0xdfff) ||
            (aFromTopRow && InitialOne) || Text.size() >= Limit)
            return false;
        Text.insert(Cursor, 1, aChar);
        ++Cursor;
        return true;
    }

    void Backspace() noexcept
    {
        if (Cursor)
            Text.erase(--Cursor, 1);
    }

    void Delete() noexcept
    {
        if (Cursor < Text.size())
            Text.erase(Cursor, 1);
    }
};

// Incoming events are observations, not proof that the local engine applied
// a change. Keep only this connection's recent numeric context.
struct Recent
{
    struct Event
    {
        uint64_t At{};
        const char* Kind{};
        uint32_t Server{}, Epoch{}, Related{};
        float Value{};
    };
    std::array<Event, 64> Buffer{};
    size_t Next{}, Count{};
    SessionBoundary::Stamp Session{};

    void Push(SessionBoundary::Stamp aSession, Event aEvent) noexcept
    {
        if (aSession != Session)
        {
            Next = Count = 0;
            Session = aSession;
        }
        Buffer[Next] = aEvent;
        Next = (Next + 1) % Buffer.size();
        if (Count < Buffer.size())
            ++Count;
    }

    template<class F>
    void Visit(SessionBoundary::Stamp aSession, uint64_t aNow, F aVisitor) const noexcept
    {
        if (aSession != Session)
            return;
        for (size_t i = 0; i < Count; ++i)
        {
            const auto& event = Buffer[(Next + Buffer.size() - Count + i) % Buffer.size()];
            if (event.At <= aNow && aNow - event.At <= 15000)
                aVisitor(event);
        }
    }
};
}
