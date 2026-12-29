#pragma once

#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace Gardner
{
// The functions that Skyrim offers to its scripts. Its own names have no case: for every word it keeps the spelling that came
// first, wherever that was. So the same function can be called IsGhost in one version of the game and isGhost in another.
class ScriptFunctions
{
public:
    void Add(std::string_view aClass, std::string_view aName, void* apFunction) { m_functions[Key(aClass, aName)] = apFunction; }

    [[nodiscard]] void* Find(std::string_view aClass, std::string_view aName) const
    {
        const auto function = m_functions.find(Key(aClass, aName));
        return function == m_functions.end() ? nullptr : function->second;
    }

    // Whether nobody has asked for this one in vain before. Several threads ask, and some of them in every frame.
    [[nodiscard]] bool FirstMiss(std::string_view aClass, std::string_view aName) const
    {
        std::scoped_lock _(m_lock);
        return m_missed.insert(Key(aClass, aName)).second;
    }

private:
    static std::string Key(std::string_view aClass, std::string_view aName)
    {
        std::string key;
        key.reserve(aClass.size() + aName.size() + 2);
        const auto add = [&key](std::string_view aText)
        {
            for (const char letter : aText)
                key += letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter - 'A' + 'a') : letter;
        };
        add(aClass);
        key += "::";
        add(aName);
        return key;
    }

    std::unordered_map<std::string, void*> m_functions;
    mutable std::unordered_set<std::string> m_missed;
    mutable std::mutex m_lock;
};
}
