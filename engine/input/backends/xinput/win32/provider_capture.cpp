/// @file provider_capture.cpp
/// @brief Win32 XInput provider setup and value capture.

#include "base/platform/win32/dynamic_library.h"
#include "input/internal/backend_writer.h"
#include "input/platform/win32/internal/device_helpers.h"
#include "input/backends/xinput/win32/internal/provider.h"

#include <array>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace GameWIP::Input::Platform::Win32
{
    namespace
    {
        using Writer = ::GameWIP::Input::Internal::BackendWriter;
        using GameWIP::Status::Types::Status;
        using StatusCode = GameWIP::Status::Types::Code;

        [[nodiscard]] float xInputTrigger(BYTE value) noexcept
        {
            return static_cast<float>(value) / 255.0F;
        }

        [[nodiscard]] float xInputAxis(SHORT value) noexcept
        {
            return value < 0 ? static_cast<float>(value) / 32768.0F : static_cast<float>(value) / 32767.0F;
        }

        [[nodiscard]] Types::ElementInfo gamepadElement(
            std::string name,
            Types::StandardId standard,
            Types::ValueKind kind,
            std::vector<Types::ComponentInfo> components,
            std::string_view sourceKey)
        {
            return Types::ElementInfo{
                .name = std::move(name),
                .persistentKey = std::string(sourceKey) + ":" + standardKey(standard),
                .identity = Types::ControlIdentity{.standard = standard},
                .kind = kind,
                .reporting = Types::ReportingMode::Absolute,
                .components = std::move(components),
                .authoritativeBackend = Types::BackendKind::XInput,
                .provenance = Types::ValueProvenance::NativeApiProcessed,
            };
        }

        void appendGamepadElements(Types::DeviceInfo &descriptor, DeviceBinding &binding, std::string_view sourceKey)
        {
            constexpr std::array<std::pair<Types::StandardId, std::string_view>, 14> buttons{{
                {Standard::Gamepad::South, "South"},
                {Standard::Gamepad::East, "East"},
                {Standard::Gamepad::West, "West"},
                {Standard::Gamepad::North, "North"},
                {Standard::Gamepad::DpadUp, "Dpad Up"},
                {Standard::Gamepad::DpadDown, "Dpad Down"},
                {Standard::Gamepad::DpadLeft, "Dpad Left"},
                {Standard::Gamepad::DpadRight, "Dpad Right"},
                {Standard::Gamepad::LeftShoulder, "Left Shoulder"},
                {Standard::Gamepad::RightShoulder, "Right Shoulder"},
                {Standard::Gamepad::Back, "Back"},
                {Standard::Gamepad::Start, "Start"},
                {Standard::Gamepad::LeftStickButton, "Left Stick Button"},
                {Standard::Gamepad::RightStickButton, "Right Stick Button"},
            }};

            for(const auto &[standard, name] : buttons)
            {
                descriptor.elements.push_back(gamepadElement(std::string(name), standard, Types::ValueKind::Boolean, {}, sourceKey));
                binding.elements.push_back({.role = ElementRole::Standard, .standard = standard});
            }

            const auto stickComponents = []
            {
                return std::vector<Types::ComponentInfo>{
                    component(0, "X", numericInfo(Types::NumericStorage::Signed16, -1.0F, 1.0F, Types::Unit::NormalizedByBackend)),
                    component(1, "Y", numericInfo(Types::NumericStorage::Signed16, -1.0F, 1.0F, Types::Unit::NormalizedByBackend)),
                };
            };
            descriptor.elements.push_back(
                gamepadElement("Left Stick", Standard::Gamepad::LeftStick, Types::ValueKind::Vector2F32, stickComponents(), sourceKey));
            binding.elements.push_back({.role = ElementRole::LeftStick, .standard = Standard::Gamepad::LeftStick});
            descriptor.elements.push_back(
                gamepadElement("Right Stick", Standard::Gamepad::RightStick, Types::ValueKind::Vector2F32, stickComponents(), sourceKey));
            binding.elements.push_back({.role = ElementRole::RightStick, .standard = Standard::Gamepad::RightStick});

            const auto triggerComponents = []
            {
                return std::vector<Types::ComponentInfo>{
                    component(0, "Value", numericInfo(Types::NumericStorage::Unsigned8, 0.0F, 1.0F, Types::Unit::NormalizedByBackend)),
                };
            };
            for(const Types::StandardId trigger : {Standard::Gamepad::LeftTrigger, Standard::Gamepad::RightTrigger})
            {
                descriptor.elements.push_back(gamepadElement(
                    trigger == Standard::Gamepad::LeftTrigger ? "Left Trigger" : "Right Trigger",
                    trigger,
                    Types::ValueKind::Float32,
                    triggerComponents(),
                    sourceKey));
                binding.elements.push_back({.role = ElementRole::Trigger, .standard = trigger});
            }
        }

        [[nodiscard]] Status registerXInputDevice(XInputProviderState &provider, Writer &writer, std::uint32_t slot, DeviceBinding *&binding)
        {
            provider.devices.reserve(provider.devices.size() + 1U);

            const std::string sourceKey = "xinput:slot:" + std::to_string(slot);
            Types::DeviceInfo descriptor{
                .name = "XInput Controller " + std::to_string(slot + 1U),
                .persistentKey = sourceKey,
                .identityConfidence = Types::IdentityConfidence::ModelOnly,
                .categories = Types::DeviceCategory::GameController,
                .connected = true,
                .sources = {Types::SourceInfo{
                    .backend = Types::BackendKind::XInput,
                    .backendName = "XInput",
                    .active = true,
                    .persistentKey = sourceKey,
                    .identityConfidence = Types::IdentityConfidence::ModelOnly,
                    .categories = Types::DeviceCategory::GameController,
                }},
            };
            DeviceBinding nextBinding{
                .categories = Types::DeviceCategory::GameController,
                .nativeSlot = slot,
                .connected = true,
                .sourceBackend = Types::BackendKind::XInput,
                .sourcePersistentKey = sourceKey,
            };
            appendGamepadElements(descriptor, nextBinding, sourceKey);

            const auto registered = writer.registerDevice(descriptor);
            if(!registered.ok())
            {
                return registered.status();
            }

            nextBinding.id = registered.value();
            for(std::size_t index = 0; index < nextBinding.elements.size(); ++index)
            {
                nextBinding.elements[index].id = descriptor.elements[index].id;
            }

            provider.devices.push_back(std::move(nextBinding));
            binding = &provider.devices.back();
            return {};
        }
    } // namespace

    /// ------------------------------------------------------------
    /// XInput module lifecycle
    /// ------------------------------------------------------------

    void releaseXInput(XInputProviderState &provider) noexcept
    {
        if(provider.xinputModule != nullptr)
        {
            FreeLibrary(provider.xinputModule);
            provider.xinputModule = nullptr;
        }
        provider.xinputGetState = nullptr;
        provider.xinputLoadAttempted = false;
        provider.xinputFailureReported = false;
        provider.xinputPackets.fill(0);
        provider.xinputHasPackets.fill(false);
        provider.xinputEnabled = false;
    }

    void loadXInput(XInputProviderState &provider) noexcept
    {
        if(provider.xinputLoadAttempted)
        {
            return;
        }
        provider.xinputLoadAttempted = true;
        constexpr std::array<const wchar_t *, 3> libraries{L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"};

        for(const wchar_t *name : libraries)
        {
            HMODULE module = LoadLibraryW(name);
            if(module == nullptr)
            {
                continue;
            }

            const auto function =
                GameWIP::Base::Platform::Win32::loadProcedure<XInputProviderState::XInputGetStateFunction>(module, "XInputGetState");
            if(function != nullptr)
            {
                provider.xinputModule = module;
                provider.xinputGetState = function;
                return;
            }
            FreeLibrary(module);
        }
    }

    /// ------------------------------------------------------------
    /// XInput state capture
    /// ------------------------------------------------------------

    Status pollXInput(XInputProviderState &provider, Writer &writer) noexcept
    {
        if(!provider.xinputEnabled || provider.xinputGetState == nullptr)
        {
            return {};
        }

        try
        {
            constexpr std::array<std::pair<WORD, Types::StandardId>, 14> buttonMap{{
                {XINPUT_GAMEPAD_A, Standard::Gamepad::South},
                {XINPUT_GAMEPAD_B, Standard::Gamepad::East},
                {XINPUT_GAMEPAD_X, Standard::Gamepad::West},
                {XINPUT_GAMEPAD_Y, Standard::Gamepad::North},
                {XINPUT_GAMEPAD_DPAD_UP, Standard::Gamepad::DpadUp},
                {XINPUT_GAMEPAD_DPAD_DOWN, Standard::Gamepad::DpadDown},
                {XINPUT_GAMEPAD_DPAD_LEFT, Standard::Gamepad::DpadLeft},
                {XINPUT_GAMEPAD_DPAD_RIGHT, Standard::Gamepad::DpadRight},
                {XINPUT_GAMEPAD_LEFT_SHOULDER, Standard::Gamepad::LeftShoulder},
                {XINPUT_GAMEPAD_RIGHT_SHOULDER, Standard::Gamepad::RightShoulder},
                {XINPUT_GAMEPAD_BACK, Standard::Gamepad::Back},
                {XINPUT_GAMEPAD_START, Standard::Gamepad::Start},
                {XINPUT_GAMEPAD_LEFT_THUMB, Standard::Gamepad::LeftStickButton},
                {XINPUT_GAMEPAD_RIGHT_THUMB, Standard::Gamepad::RightStickButton},
            }};
            constexpr std::array<Types::StandardId, 2> triggerMap{Standard::Gamepad::LeftTrigger, Standard::Gamepad::RightTrigger};
            Status firstFailure{};
            const auto publish = [&writer, &firstFailure](Types::ElementId id, const Types::Value &value)
            {
                const Status reportStatus = writer.report(id, value, false, {}, Types::EventCause::Reported, false);
                if(!reportStatus.ok() && firstFailure.ok())
                {
                    firstFailure = reportStatus;
                }
            };

            for(std::size_t slotIndex = 0; slotIndex < provider.xinputPackets.size(); ++slotIndex)
            {
                const DWORD slot = static_cast<DWORD>(slotIndex);
                XINPUT_STATE packet{};
                const DWORD result = provider.xinputGetState(slot, &packet);
                DeviceBinding *gamepad =
                    findDevice(provider, Types::BackendKind::XInput, Types::DeviceCategory::GameController, static_cast<std::uint32_t>(slot));

                if(result != ERROR_SUCCESS)
                {
                    if(gamepad != nullptr && gamepad->connected)
                    {
                        const Status disconnectStatus = writer.setSourceConnected(
                            gamepad->id,
                            gamepad->sourceBackend,
                            gamepad->sourcePersistentKey,
                            false,
                            Types::EventCause::Disconnected);
                        if(!disconnectStatus.ok() && firstFailure.ok())
                        {
                            firstFailure = disconnectStatus;
                        }
                        gamepad->connected = false;
                    }
                    provider.xinputHasPackets[slotIndex] = false;
                    continue;
                }

                if(gamepad == nullptr)
                {
                    const Status registrationStatus = registerXInputDevice(provider, writer, slot, gamepad);
                    if(!registrationStatus.ok())
                    {
                        if(firstFailure.ok())
                        {
                            firstFailure = registrationStatus;
                        }
                        continue;
                    }
                }
                else if(!gamepad->connected)
                {
                    const Status reconnectStatus = writer.setSourceConnected(
                        gamepad->id,
                        gamepad->sourceBackend,
                        gamepad->sourcePersistentKey,
                        true,
                        Types::EventCause::Resynchronized);
                    if(!reconnectStatus.ok() && firstFailure.ok())
                    {
                        firstFailure = reconnectStatus;
                    }
                    gamepad->connected = true;
                }

                if(provider.xinputHasPackets[slotIndex] && provider.xinputPackets[slotIndex] == packet.dwPacketNumber)
                {
                    continue;
                }

                provider.xinputPackets[slotIndex] = packet.dwPacketNumber;
                provider.xinputHasPackets[slotIndex] = true;

                const WORD buttons = packet.Gamepad.wButtons;
                for(const auto &[mask, standard] : buttonMap)
                {
                    if(ElementBinding *button = standardElement(*gamepad, standard); button != nullptr)
                    {
                        publish(button->id, (buttons & mask) != 0);
                    }
                }

                if(ElementBinding *leftStick = findRole(*gamepad, ElementRole::LeftStick); leftStick != nullptr)
                {
                    publish(leftStick->id, Types::Vector2F32{xInputAxis(packet.Gamepad.sThumbLX), xInputAxis(packet.Gamepad.sThumbLY)});
                }

                if(ElementBinding *rightStick = findRole(*gamepad, ElementRole::RightStick); rightStick != nullptr)
                {
                    publish(rightStick->id, Types::Vector2F32{xInputAxis(packet.Gamepad.sThumbRX), xInputAxis(packet.Gamepad.sThumbRY)});
                }

                const std::array<BYTE, 2> triggerValues{packet.Gamepad.bLeftTrigger, packet.Gamepad.bRightTrigger};
                for(std::size_t index = 0; index < triggerValues.size(); ++index)
                {
                    if(ElementBinding *trigger = standardElement(*gamepad, triggerMap[index]); trigger != nullptr)
                    {
                        publish(trigger->id, xInputTrigger(triggerValues[index]));
                    }
                }
            }

            return firstFailure;
        }
        catch(const std::bad_alloc &)
        {
            return status(StatusCode::OutOfMemory);
        }
    }
} // namespace GameWIP::Input::Platform::Win32
