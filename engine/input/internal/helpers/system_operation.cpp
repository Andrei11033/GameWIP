/// @file system_operation.cpp
/// @brief Validates System session ownership for fallible operations.

#include "system_operation.h"

#include <thread>

namespace GameWIP::Input::Internal::Helpers
{
    using GameWIP::Status::Types::Code;
    using GameWIP::Status::Types::Status;

    /// ------------------------------------------------------------
    /// Status and ownership checks
    /// ------------------------------------------------------------

    Status makeStatus(Code code) noexcept
    {
        return Status(code);
    }

    Status requireOwner(const SystemState &state) noexcept
    {
        if(!state.open)
        {
            return {};
        }

        return state.ownerThread == std::this_thread::get_id() ? Status{} : makeStatus(Code::ResourceBusy);
    }

    Status requireOpenOwner(const SystemState &state) noexcept
    {
        if(!state.open)
        {
            return makeStatus(Code::NotOpen);
        }

        if(state.closing)
        {
            return makeStatus(Code::ResourceBusy);
        }

        return state.ownerThread == std::this_thread::get_id() ? Status{} : makeStatus(Code::ResourceBusy);
    }
} // namespace GameWIP::Input::Internal::Helpers
