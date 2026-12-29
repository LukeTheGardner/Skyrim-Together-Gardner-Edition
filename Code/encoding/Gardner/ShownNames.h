#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>

namespace Gardner
{
// Shows a player to everybody under another name than that of their character. The host keeps the names in a small private file of
// lines like "Dragonslayer of the North = Anna". Nobody else needs it, and without a line everything stays as it is.
class ShownNames
{
public:
    static constexpr size_t kLongest = 24; // letters
    static constexpr size_t kMost = 64;    // lines

    // How many lines it could not use, for a word in the log. Their characters keep their own names.
    size_t Read(std::string_view aText)
    {
        m_names.clear();
        size_t unusable{};
        if (aText.starts_with("\xEF\xBB\xBF"))
            aText.remove_prefix(3);
        while (!aText.empty())
        {
            const auto end = aText.find_first_of("\r\n");
            const auto line = Trim(aText.substr(0, end));
            aText.remove_prefix(end == std::string_view::npos ? aText.size() : end + 1);
            if (line.empty() || line.front() == '#')
                continue;
            // A character can be called almost anything, a shown name has no such sign.
            const auto sign = line.rfind('=');
            const auto character = Trim(line.substr(0, sign));
            const auto shown = sign == std::string_view::npos ? std::string_view{} : Trim(line.substr(sign + 1));
            if (character.empty() || !Readable(shown) || m_names.size() >= kMost || m_names.contains(Plain(character)) || Gives(shown))
                ++unusable;
            else
                m_names.emplace(Plain(character), shown);
        }
        return unusable;
    }

    [[nodiscard]] size_t Count() const noexcept { return m_names.size(); }

    // The name for a character who has just come. arOthers are the others on the server, each with GetCharacterName and GetUsername.
    // The same character can be there twice for a moment, when somebody comes back before their old connection has ended.
    template <class Players> [[nodiscard]] std::string For(std::string_view aCharacter, Players& arOthers) const
    {
        const auto given = m_names.find(Plain(aCharacter));
        const auto& wanted = given == m_names.end() ? std::string(aCharacter) : given->second;
        for (const auto* pOther : arOthers)
        {
            const std::string_view character(pOther->GetCharacterName().c_str()), shown(pOther->GetUsername().c_str());
            if (Plain(character) == Plain(aCharacter) || Plain(shown) != Plain(wanted))
                continue;
            // Two characters may have the same name of their own. A given one belongs to one player only.
            if (given != m_names.end())
                return std::string(aCharacter);
            if (Plain(character) != Plain(shown))
                return wanted + " 2";
        }
        return wanted;
    }

private:
    static std::string_view Trim(std::string_view aText) noexcept
    {
        const auto first = aText.find_first_not_of(" \t");
        return first == std::string_view::npos ? std::string_view{} : aText.substr(first, aText.find_last_not_of(" \t") - first + 1);
    }

    // For comparing. Only the letters of plain English have another size here.
    static std::string Plain(std::string_view aText)
    {
        std::string plain(Trim(aText));
        for (char& letter : plain)
            if (letter >= 'A' && letter <= 'Z')
                letter = static_cast<char>(letter - 'A' + 'a');
        return plain;
    }

    [[nodiscard]] bool Gives(std::string_view aShown) const
    {
        for (const auto& [character, shown] : m_names)
            if (Plain(shown) == Plain(aShown))
                return true;
        return false;
    }

    // Letters of any script, digits and what a name is written with. No signs that a menu or the chat could take for something else,
    // and nothing that is invisible or turns the text around.
    static bool Readable(std::string_view aName) noexcept
    {
        size_t length{};
        bool letter{};
        for (size_t i = 0; i < aName.size(); ++length)
        {
            const auto first = static_cast<uint8_t>(aName[i++]);
            if (first < 0x80)
            {
                const bool counts = (first >= '0' && first <= '9') || (first >= 'A' && first <= 'Z') || (first >= 'a' && first <= 'z');
                if (!counts && first != ' ' && first != '-' && first != '\'' && first != '.')
                    return false;
                letter |= counts;
                continue;
            }
            const size_t more = first >= 0xC3 && first < 0xE0 ? 1 : first >= 0xE0 && first < 0xF0 ? 2 : 0;
            uint32_t code = more == 1 ? first & 0x1F : first & 0x0F;
            if (!more || aName.size() - i < more)
                return false;
            for (size_t k = 0; k < more; ++k)
            {
                const auto next = static_cast<uint8_t>(aName[i++]);
                if ((next & 0xC0) != 0x80)
                    return false;
                code = code << 6 | (next & 0x3F);
            }
            if ((more == 2 && code < 0x800) || (code >= 0x2000 && code < 0x3040) || code >= 0xD7A4)
                return false;
            letter = true;
        }
        return letter && length <= kLongest;
    }

    std::map<std::string, std::string> m_names; // by the plain name of the character
};
}
