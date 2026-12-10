/// @file input_control_helpers.h
/// @brief Private metadata helpers shared by Debug and Trace Input reports.

#pragma once

#include "input/system.h"
#include "input/types.h"
#include "logger/logging.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace GameWIP::Game::RuntimeDiagnostics::InputControlEvents::Internal
{
    namespace Logger = GameWIP::Logger;
    namespace Types = GameWIP::Input::Types;

    // Control lookup and classification

    [[nodiscard]] const Types::DeviceInfo *findDevice(const GameWIP::Input::System &input, Types::DeviceId id);
    [[nodiscard]] const Types::ElementInfo *findElement(const Types::DeviceInfo *device, Types::ElementId id);
    [[nodiscard]] std::string controlName(const Types::ElementInfo *element, Types::ElementId id);
    [[nodiscard]] std::string controlName(const Types::DeviceInfo *device, Types::ControlIdentity identity);
    [[nodiscard]] std::string_view controlCategory(Types::ControlIdentity identity) noexcept;
    [[nodiscard]] std::string_view controlCategory(const Types::DeviceInfo *device, Types::ControlIdentity identity);
    [[nodiscard]] bool isSensorControl(Types::ControlIdentity identity) noexcept;
    [[nodiscard]] std::string_view controlCategory(const Types::ElementInfo *element);
    [[nodiscard]] bool isSensorControl(const Types::ElementInfo *element) noexcept;
    // Structured event metadata

    [[nodiscard]] Logger::Record eventRecord(const Types::Event &event, std::uint64_t captureSequence);
    void addDeviceFields(Logger::Record &record, const Types::DeviceInfo *device, Types::DeviceId id);
    void addIdentityFields(Logger::Record &record, Types::ControlIdentity identity);
} // namespace GameWIP::Game::RuntimeDiagnostics::InputControlEvents::Internal
