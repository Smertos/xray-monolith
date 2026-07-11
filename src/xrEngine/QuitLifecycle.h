#pragma once

namespace xray::engine
{
class QuitLifecycle
{
public:
    enum class State
    {
        Running,
        Requested,
        Completed,
    };

    bool TryRequest() noexcept
    {
        if (m_state != State::Running)
            return false;

        m_state = State::Requested;
        return true;
    }

    bool Complete() noexcept
    {
        if (m_state == State::Completed)
            return false;

        m_state = State::Completed;
        return true;
    }

    bool IsComplete() const noexcept { return m_state == State::Completed; }

private:
    State m_state = State::Running;
};
} // namespace xray::engine
