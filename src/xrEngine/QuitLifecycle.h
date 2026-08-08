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
        DesktopExit,
        Completed,
    };

    bool TryRequest() noexcept
    {
        if (m_state != State::Running)
            return false;

        m_state = State::Requested;
        return true;
    }

    bool TryDesktopExit() noexcept
    {
        if (m_state != State::Running)
            return false;

        m_state = State::DesktopExit;
        return true;
    }

    bool Complete() noexcept
    {
        if (m_state == State::Completed)
            return false;

        m_state = State::Completed;
        return true;
    }

    bool IsComplete() const noexcept
    {
        return m_state == State::DesktopExit || m_state == State::Completed;
    }
    bool IsDesktopExit() const noexcept { return m_state == State::DesktopExit; }

private:
    State m_state = State::Running;
};
} // namespace xray::engine
