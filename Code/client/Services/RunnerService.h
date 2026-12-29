#pragma once

#include <TiltedCore/TaskQueue.hpp>
#include <Gardner/SessionBoundary.h>
#include <type_traits>

struct PapyrusFunctionRegisterEvent;

struct UpdateEvent;

/**
 * @brief Dispatches events.
 */
struct RunnerService
{
    RunnerService(entt::dispatcher& aDispatcher) noexcept;
    ~RunnerService() noexcept = default;

    TP_NOCOPYMOVE(RunnerService);

    /**
     * @brief Executes all queued events every frame.
     */
    void OnUpdate(const UpdateEvent& acUpdateEvent) noexcept;

    /**
     * @brief Queues an event for OnUpdate() to execute.
     */
    template <class T> void Trigger(T acEvent)
    {
        // VM registrations describe the entire running game. Other events refer to one load and link.
        auto invoke = [event = std::move(acEvent), this]() { m_dispatcher.trigger(std::move(event)); };
        if constexpr (std::is_same_v<T, PapyrusFunctionRegisterEvent>)
            m_runner.Add(std::move(invoke));
        else
            Queue(std::move(invoke));
    }

    /**
     * @brief Queues a lambda for OnUpdate() to execute.
     */
    void Queue(std::function<void()> aFunctor) noexcept;

private:
    entt::dispatcher& m_dispatcher;
    TiltedPhoques::TaskQueue m_runner;
};
