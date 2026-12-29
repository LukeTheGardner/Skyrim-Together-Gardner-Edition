#include <TiltedOnlinePCH.h>

#include <Events/PapyrusFunctionRegisterEvent.h>

#include <Services/PapyrusService.h>

PapyrusService::PapyrusService(entt::dispatcher& aDispatcher) noexcept
{
    m_papyrusFunctionRegisterConnection = aDispatcher.sink<PapyrusFunctionRegisterEvent>().connect<&PapyrusService::HandlePapyrusFunctionEvent>(this);
}

const void* PapyrusService::Get(const String& acNamespace, const String& acFunction) const noexcept
{
    const std::string_view scope(acNamespace.c_str()), name(acFunction.c_str());
    const void* pFunction = m_functions.Find(scope, name);
    if (!pFunction && m_functions.FirstMiss(scope, name))
        spdlog::error("This version of Skyrim has no script function {}.{}", scope, name);

    return pFunction;
}

void PapyrusService::HandlePapyrusFunctionEvent(const PapyrusFunctionRegisterEvent& acEvent) noexcept
{
    m_functions.Add(acEvent.Namespace.c_str(), acEvent.Name.c_str(), acEvent.Function);
}
