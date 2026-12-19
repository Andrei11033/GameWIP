/// @file gameinput.cpp
/// @brief Windows GameInput device discovery and polling.

#include "base/platform/win32/dynamic_library.h"
#include "input/backends/game_input/win32/backend_policy.h"
#include "input/internal/backend_writer.h"
#include "input/internal/provider_registry.h"
#include "input/backends/game_input/win32/internal/provider.h"
#include "input/platform/win32/internal/device_helpers.h"
#include "input/platform/win32/internal/device_metadata.h"
#include "input/platform/win32/internal/unicode.h"
#include "input/platform/win32/internal/keyboard_mapping.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <format>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>

#include <GameInput.h>

namespace GameWIP::Input::Platform::Win32
{
    namespace GameInputApi = ::GameInput::v1;

    namespace
    {
        constexpr std::uint32_t kGameInputDeviceKindMask =
            static_cast<std::uint32_t>(GameInputApi::GameInputKindController) | static_cast<std::uint32_t>(GameInputApi::GameInputKindKeyboard) |
            static_cast<std::uint32_t>(GameInputApi::GameInputKindMouse) | static_cast<std::uint32_t>(GameInputApi::GameInputKindArcadeStick) |
            static_cast<std::uint32_t>(GameInputApi::GameInputKindFlightStick) | static_cast<std::uint32_t>(GameInputApi::GameInputKindGamepad) |
            static_cast<std::uint32_t>(GameInputApi::GameInputKindRacingWheel) | static_cast<std::uint32_t>(GameInputApi::GameInputKindUiNavigation);
        constexpr GameInputApi::GameInputKind kGameInputDeviceKinds = static_cast<GameInputApi::GameInputKind>(kGameInputDeviceKindMask);
        constexpr GameInputApi::GameInputDeviceStatus kGameInputDeviceStatusFilter = GameInputApi::GameInputDeviceConnected;

        struct GameInputMouseButtonControl
        {
            GameInputApi::GameInputMouseButtons button;
            Types::StandardId standard;
            std::string_view name;
        };

        constexpr std::array<GameInputMouseButtonControl, 5> kMouseButtons{{
            {GameInputApi::GameInputMouseLeftButton, Standard::Mouse::Left, "Left Button"},
            {GameInputApi::GameInputMouseRightButton, Standard::Mouse::Right, "Right Button"},
            {GameInputApi::GameInputMouseMiddleButton, Standard::Mouse::Middle, "Middle Button"},
            {GameInputApi::GameInputMouseButton4, Standard::Mouse::X1, "X1 Button"},
            {GameInputApi::GameInputMouseButton5, Standard::Mouse::X2, "X2 Button"},
        }};

        struct GameInputMouseWheelTiltControl
        {
            GameInputApi::GameInputMouseButtons button;
            ElementRole role;
            std::string_view name;
            std::string_view key;
        };

        constexpr std::array<GameInputMouseWheelTiltControl, 2> kMouseWheelTiltControls{{
            {GameInputApi::GameInputMouseWheelTiltLeft, ElementRole::MouseWheelTiltLeft, "Wheel Tilt Left", "mouse:wheel-tilt-left"},
            {GameInputApi::GameInputMouseWheelTiltRight, ElementRole::MouseWheelTiltRight, "Wheel Tilt Right", "mouse:wheel-tilt-right"},
        }};

        template <typename Interface> struct InterfaceReleaser
        {
            void operator()(Interface *value) const noexcept
            {
                if(value != nullptr)
                {
                    value->Release();
                }
            }
        };

        template <typename Interface> using InterfaceReference = std::unique_ptr<Interface, InterfaceReleaser<Interface>>;

        struct ModuleReleaser
        {
            void operator()(std::remove_pointer_t<HMODULE> *module) const noexcept
            {
                if(module != nullptr)
                {
                    FreeLibrary(module);
                }
            }
        };

        using ModuleReference = std::unique_ptr<std::remove_pointer_t<HMODULE>, ModuleReleaser>;

        using GameInputDeviceReference = InterfaceReference<GameInputApi::IGameInputDevice>;
        using GameInputReadingReference = InterfaceReference<GameInputApi::IGameInputReading>;

        using GameInputInitializeFunction = HRESULT(WINAPI *)(REFIID interfaceId, void **instance);
        using GameInputCreateFunction = HRESULT(WINAPI *)(void **legacy);

        /// ------------------------------------------------------------
        /// Device metadata helpers
        /// ------------------------------------------------------------

        [[nodiscard]] bool hasInputKind(GameInputApi::GameInputKind inputKinds, GameInputApi::GameInputKind kind) noexcept
        {
            return (static_cast<std::uint32_t>(inputKinds) & static_cast<std::uint32_t>(kind)) != 0;
        }

        [[nodiscard]] bool isControllerInput(GameInputApi::GameInputKind inputKinds) noexcept
        {
            constexpr std::uint32_t kControllerKinds = static_cast<std::uint32_t>(GameInputApi::GameInputKindController) |
                                                       static_cast<std::uint32_t>(GameInputApi::GameInputKindGamepad) |
                                                       static_cast<std::uint32_t>(GameInputApi::GameInputKindArcadeStick) |
                                                       static_cast<std::uint32_t>(GameInputApi::GameInputKindFlightStick) |
                                                       static_cast<std::uint32_t>(GameInputApi::GameInputKindRacingWheel) |
                                                       static_cast<std::uint32_t>(GameInputApi::GameInputKindUiNavigation);
            return (static_cast<std::uint32_t>(inputKinds) & kControllerKinds) != 0;
        }

        [[nodiscard]] Types::DeviceCategory categoriesForInput(GameInputApi::GameInputKind inputKinds) noexcept
        {
            Types::DeviceCategory categories = Types::DeviceCategory::None;
            if(isControllerInput(inputKinds))
            {
                categories |= Types::DeviceCategory::GameController;
            }
            if(hasInputKind(inputKinds, GameInputApi::GameInputKindKeyboard))
            {
                categories |= Types::DeviceCategory::Keyboard;
            }
            if(hasInputKind(inputKinds, GameInputApi::GameInputKindMouse))
            {
                // GameInput mouse readings expose relative controls and absolute pointer position.
                categories |= Types::DeviceCategory::Mouse | Types::DeviceCategory::Pointer;
            }
            return categories;
        }

        [[nodiscard]] GameInputDeviceState *gameInputStateAt(GameInputProviderState &provider, std::size_t deviceIndex) noexcept
        {
            return deviceIndex < provider.gameInputDevices.size() ? &provider.gameInputDevices[deviceIndex] : nullptr;
        }

        [[nodiscard]] bool gameInputButtonStateAt(const GameInputDeviceState &state, std::size_t buttonIndex) noexcept
        {
            if(state.controllerButtons == nullptr || buttonIndex >= state.controllerButtonCapacity)
            {
                return false;
            }
#if defined(__clang__)
#pragma clang unsafe_buffer_usage begin
#endif
            const bool pressed = state.controllerButtons[buttonIndex];
#if defined(__clang__)
#pragma clang unsafe_buffer_usage end
#endif
            return pressed;
        }

        [[nodiscard]] ElementBinding *keyboardElement(DeviceBinding &binding, GameInputDeviceState &state, std::uint32_t usage) noexcept
        {
            const auto keyboardEnd = binding.elements.begin() + static_cast<std::ptrdiff_t>(state.keyboardElementCount);
            const auto element = std::lower_bound(
                binding.elements.begin(),
                keyboardEnd,
                usage,
                [](const ElementBinding &candidate, std::uint32_t value)
                {
                    return candidate.nativeIndex < value;
                });
            return element != keyboardEnd && element->nativeIndex == usage ? &(*element) : nullptr;
        }

        [[nodiscard]] bool subtractCounter(std::int64_t current, std::int64_t previous, std::int64_t &delta) noexcept
        {
            if((previous > 0 && current < std::numeric_limits<std::int64_t>::min() + previous) ||
               (previous < 0 && current > std::numeric_limits<std::int64_t>::max() + previous))
            {
                return false;
            }

            delta = current - previous;
            return true;
        }

        /// ------------------------------------------------------------
        /// Input descriptors
        /// ------------------------------------------------------------

        using Writer = Internal::BackendWriter;
        using OperationStatus = GameWIP::Status::Types::Status;

        [[nodiscard]] Types::ElementInfo gameInputElement(
            std::string name,
            std::string_view key,
            std::optional<Types::StandardId> standard,
            Types::ValueKind kind,
            Types::ReportingMode reporting,
            std::vector<Types::ComponentInfo> components,
            std::string_view sourceKey,
            Types::ControlCategory categories,
            std::optional<Types::HidControlId> hidIdentity = std::nullopt)
        {
            std::string persistentKey;
            if(!sourceKey.empty())
            {
                // Element keys share a logical device across backends only when their metadata is identical.
                // Keep GameInput's source controls in their own namespace; canonical identity handles logical aggregation.
                persistentKey.assign("gameinput:");
                persistentKey.append(sourceKey);
                persistentKey.push_back(':');
                persistentKey.append(key);
            }

            std::optional<Types::HidControlId> hid = hidIdentity;
            if(!hid.has_value() && standard.has_value() && standard->domain == Types::StandardDomain::Keyboard)
            {
                hid = Types::HidControlId{.usagePage = 0x07, .usage = standard->code};
            }
            else if(!hid.has_value() && standard.has_value() && standard->domain == Types::StandardDomain::Mouse && standard->code <= 0x05)
            {
                hid = Types::HidControlId{.usagePage = 0x09, .usage = standard->code};
            }

            return Types::ElementInfo{
                .name = std::move(name),
                .persistentKey = std::move(persistentKey),
                .identity = Types::ControlIdentity{.standard = standard, .hid = hid},
                .categories = categories,
                .controlKind = Types::controlKindFromCategories(categories),
                .kind = kind,
                .reporting = reporting,
                .components = std::move(components),
                .authoritativeBackend = Types::BackendKind::GameInput,
                .provenance = Types::ValueProvenance::NativeApiProcessed,
            };
        }

        void appendGameInputElement(
            Types::DeviceInfo &descriptor,
            DeviceBinding &binding,
            Types::ElementInfo element,
            ElementRole role,
            std::uint32_t nativeIndex = 0)
        {
            binding.elements.push_back({
                .role = role,
                .standard = element.identity.standard.value_or(Types::StandardId{}),
                .nativeIndex = nativeIndex,
            });
            descriptor.elements.push_back(std::move(element));
        }

        void appendGameInputKeyboard(Types::DeviceInfo &descriptor, DeviceBinding &binding, GameInputDeviceState &state, std::string_view sourceKey)
        {
            constexpr std::array<std::pair<std::uint32_t, std::uint32_t>, 4> usageRanges{{
                {0x04U, 0x31U},
                {0x33U, 0x65U},
                {0x68U, 0x73U},
                {0xE0U, 0xE7U},
            }};
            for(const auto &[firstUsage, lastUsage] : usageRanges)
            {
                for(std::uint32_t usage = firstUsage; usage <= lastUsage; ++usage)
                {
                    const std::optional<Types::StandardId> standard =
                        isStandardKeyboardUsage(usage) ? std::optional<Types::StandardId>{Types::StandardId{Types::StandardDomain::Keyboard, usage}}
                                                       : std::nullopt;
                    const std::string key = standard.has_value() ? standardKey(*standard) : "control:7:" + std::to_string(usage);
                    const std::string name = usage == 0x65U ? "Application/Menu" : "Keyboard Usage " + std::to_string(usage);
                    appendGameInputElement(
                        descriptor,
                        binding,
                        gameInputElement(
                            name,
                            key,
                            standard,
                            Types::ValueKind::Boolean,
                            Types::ReportingMode::Absolute,
                            {},
                            sourceKey,
                            Types::ControlCategory::Key,
                            Types::HidControlId{.usagePage = 0x07, .usage = usage}),
                        ElementRole::Standard,
                        usage);
                }
            }
            state.keyboardElementCount = static_cast<std::uint16_t>(binding.elements.size());
        }

        void appendGameInputMouse(
            Types::DeviceInfo &descriptor,
            DeviceBinding &binding,
            std::string_view sourceKey,
            const GameInputApi::GameInputMouseInfo *mouseInfo)
        {
            if(mouseInfo != nullptr)
            {
                const std::uint32_t supportedButtons = static_cast<std::uint32_t>(mouseInfo->supportedButtons);
                for(const GameInputMouseButtonControl &control : kMouseButtons)
                {
                    if((supportedButtons & static_cast<std::uint32_t>(control.button)) == 0)
                    {
                        continue;
                    }

                    appendGameInputElement(
                        descriptor,
                        binding,
                        gameInputElement(
                            std::string(control.name),
                            standardKey(control.standard),
                            control.standard,
                            Types::ValueKind::Boolean,
                            Types::ReportingMode::Absolute,
                            {},
                            sourceKey,
                            Types::ControlCategory::Button),
                        ElementRole::Standard);
                }

                for(const GameInputMouseWheelTiltControl &control : kMouseWheelTiltControls)
                {
                    if((supportedButtons & static_cast<std::uint32_t>(control.button)) == 0)
                    {
                        continue;
                    }

                    appendGameInputElement(
                        descriptor,
                        binding,
                        gameInputElement(
                            std::string(control.name),
                            control.key,
                            std::nullopt,
                            Types::ValueKind::Boolean,
                            Types::ReportingMode::Absolute,
                            {},
                            sourceKey,
                            Types::ControlCategory::Button),
                        control.role);
                }
            }

            appendGameInputElement(
                descriptor,
                binding,
                gameInputElement(
                    "Movement",
                    "mouse:movement",
                    Standard::Mouse::Movement,
                    Types::ValueKind::Vector2I64,
                    Types::ReportingMode::Relative,
                    {component(0, "X", numericInfo(Types::NumericStorage::Signed32, {}, {}, Types::Unit::Pixel)),
                     component(1, "Y", numericInfo(Types::NumericStorage::Signed32, {}, {}, Types::Unit::Pixel))},
                    sourceKey,
                    Types::ControlCategory::Axis | Types::ControlCategory::Pointer),
                ElementRole::MouseMovement);
            if(mouseInfo != nullptr && (mouseInfo->hasWheelX || mouseInfo->hasWheelY))
            {
                appendGameInputElement(
                    descriptor,
                    binding,
                    gameInputElement(
                        "Wheel",
                        "mouse:wheel",
                        Standard::Mouse::Wheel,
                        Types::ValueKind::Vector2F32,
                        Types::ReportingMode::Relative,
                        {component(0, "Vertical", numericInfo(Types::NumericStorage::Signed16, {}, {}, Types::Unit::Count)),
                         component(1, "Horizontal", numericInfo(Types::NumericStorage::Signed16, {}, {}, Types::Unit::Count))},
                        sourceKey,
                        Types::ControlCategory::Wheel),
                    ElementRole::MouseWheel);
            }
            appendGameInputElement(
                descriptor,
                binding,
                gameInputElement(
                    "Position",
                    "pointer:position",
                    Standard::Pointer::Position,
                    Types::ValueKind::Vector2I64,
                    Types::ReportingMode::Absolute,
                    {component(0, "X", numericInfo(Types::NumericStorage::Signed32, {}, {}, Types::Unit::Pixel)),
                     component(1, "Y", numericInfo(Types::NumericStorage::Signed32, {}, {}, Types::Unit::Pixel))},
                    sourceKey,
                    Types::ControlCategory::Axis | Types::ControlCategory::Pointer),
                ElementRole::PointerPosition);
        }

        void appendGameInputGamepad(Types::DeviceInfo &descriptor, DeviceBinding &binding, std::string_view sourceKey)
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
                appendGameInputElement(
                    descriptor,
                    binding,
                    gameInputElement(
                        std::string(name),
                        standardKey(standard),
                        standard,
                        Types::ValueKind::Boolean,
                        Types::ReportingMode::Absolute,
                        {},
                        sourceKey,
                        Types::ControlCategory::Button),
                    ElementRole::Standard);
            }

            const auto stickComponents = []
            {
                return std::vector<Types::ComponentInfo>{
                    component(0, "X", numericInfo(Types::NumericStorage::Signed16, -1.0F, 1.0F, Types::Unit::NormalizedByBackend)),
                    component(1, "Y", numericInfo(Types::NumericStorage::Signed16, -1.0F, 1.0F, Types::Unit::NormalizedByBackend)),
                };
            };
            for(const auto &[standard, name] :
                {std::pair{Standard::Gamepad::LeftStick, "Left Stick"}, std::pair{Standard::Gamepad::RightStick, "Right Stick"}})
            {
                appendGameInputElement(
                    descriptor,
                    binding,
                    gameInputElement(
                        std::string(name),
                        standardKey(standard),
                        standard,
                        Types::ValueKind::Vector2F32,
                        Types::ReportingMode::Absolute,
                        stickComponents(),
                        sourceKey,
                        Types::ControlCategory::Axis),
                    standard == Standard::Gamepad::LeftStick ? ElementRole::LeftStick : ElementRole::RightStick);
            }

            const auto triggerComponents = []
            {
                return std::vector<Types::ComponentInfo>{
                    component(0, "Value", numericInfo(Types::NumericStorage::Unsigned8, 0.0F, 1.0F, Types::Unit::NormalizedByBackend)),
                };
            };
            for(const auto &[standard, name] :
                {std::pair{Standard::Gamepad::LeftTrigger, "Left Trigger"}, std::pair{Standard::Gamepad::RightTrigger, "Right Trigger"}})
            {
                appendGameInputElement(
                    descriptor,
                    binding,
                    gameInputElement(
                        std::string(name),
                        standardKey(standard),
                        standard,
                        Types::ValueKind::Float32,
                        Types::ReportingMode::Absolute,
                        triggerComponents(),
                        sourceKey,
                        Types::ControlCategory::Axis),
                    ElementRole::Trigger);
            }
        }

        struct LabeledGamepadControl
        {
            Types::StandardId standard{};
            std::string_view name{};
        };

        using GameInputLabelControl = std::pair<GameInputApi::GameInputLabel, LabeledGamepadControl>;

        // Only explicit semantic labels map to shared controls; numeric positions remain backend-local.
        constexpr std::array kGameInputButtonControls{
            GameInputLabelControl{GameInputApi::GameInputLabelXboxA, {Standard::Gamepad::South, "South"}},
            GameInputLabelControl{GameInputApi::GameInputLabelIconCross, {Standard::Gamepad::South, "South"}},
            GameInputLabelControl{GameInputApi::GameInputLabelXboxB, {Standard::Gamepad::East, "East"}},
            GameInputLabelControl{GameInputApi::GameInputLabelIconCircle, {Standard::Gamepad::East, "East"}},
            GameInputLabelControl{GameInputApi::GameInputLabelXboxX, {Standard::Gamepad::West, "West"}},
            GameInputLabelControl{GameInputApi::GameInputLabelIconSquare, {Standard::Gamepad::West, "West"}},
            GameInputLabelControl{GameInputApi::GameInputLabelXboxY, {Standard::Gamepad::North, "North"}},
            GameInputLabelControl{GameInputApi::GameInputLabelIconTriangle, {Standard::Gamepad::North, "North"}},
            GameInputLabelControl{GameInputApi::GameInputLabelXboxDPadUp, {Standard::Gamepad::DpadUp, "D-pad Up"}},
            GameInputLabelControl{GameInputApi::GameInputLabelIconDPadUp, {Standard::Gamepad::DpadUp, "D-pad Up"}},
            GameInputLabelControl{GameInputApi::GameInputLabelXboxDPadDown, {Standard::Gamepad::DpadDown, "D-pad Down"}},
            GameInputLabelControl{GameInputApi::GameInputLabelIconDPadDown, {Standard::Gamepad::DpadDown, "D-pad Down"}},
            GameInputLabelControl{GameInputApi::GameInputLabelXboxDPadLeft, {Standard::Gamepad::DpadLeft, "D-pad Left"}},
            GameInputLabelControl{GameInputApi::GameInputLabelIconDPadLeft, {Standard::Gamepad::DpadLeft, "D-pad Left"}},
            GameInputLabelControl{GameInputApi::GameInputLabelXboxDPadRight, {Standard::Gamepad::DpadRight, "D-pad Right"}},
            GameInputLabelControl{GameInputApi::GameInputLabelIconDPadRight, {Standard::Gamepad::DpadRight, "D-pad Right"}},
            GameInputLabelControl{GameInputApi::GameInputLabelXboxLeftShoulder, {Standard::Gamepad::LeftShoulder, "Left Shoulder"}},
            GameInputLabelControl{GameInputApi::GameInputLabelLB, {Standard::Gamepad::LeftShoulder, "Left Shoulder"}},
            GameInputLabelControl{GameInputApi::GameInputLabelL1, {Standard::Gamepad::LeftShoulder, "Left Shoulder"}},
            GameInputLabelControl{GameInputApi::GameInputLabelXboxRightShoulder, {Standard::Gamepad::RightShoulder, "Right Shoulder"}},
            GameInputLabelControl{GameInputApi::GameInputLabelRB, {Standard::Gamepad::RightShoulder, "Right Shoulder"}},
            GameInputLabelControl{GameInputApi::GameInputLabelR1, {Standard::Gamepad::RightShoulder, "Right Shoulder"}},
            GameInputLabelControl{GameInputApi::GameInputLabelXboxBack, {Standard::Gamepad::Back, "Back"}},
            GameInputLabelControl{GameInputApi::GameInputLabelXboxView, {Standard::Gamepad::Back, "Back"}},
            GameInputLabelControl{GameInputApi::GameInputLabelBack, {Standard::Gamepad::Back, "Back"}},
            GameInputLabelControl{GameInputApi::GameInputLabelView, {Standard::Gamepad::Back, "Back"}},
            GameInputLabelControl{GameInputApi::GameInputLabelSelect, {Standard::Gamepad::Back, "Back"}},
            GameInputLabelControl{GameInputApi::GameInputLabelXboxStart, {Standard::Gamepad::Start, "Start"}},
            GameInputLabelControl{GameInputApi::GameInputLabelXboxMenu, {Standard::Gamepad::Start, "Start"}},
            GameInputLabelControl{GameInputApi::GameInputLabelStart, {Standard::Gamepad::Start, "Start"}},
            GameInputLabelControl{GameInputApi::GameInputLabelMenu, {Standard::Gamepad::Start, "Start"}},
            GameInputLabelControl{GameInputApi::GameInputLabelOptions, {Standard::Gamepad::Start, "Start"}},
            GameInputLabelControl{GameInputApi::GameInputLabelXboxGuide, {Standard::Gamepad::Guide, "Guide"}},
            GameInputLabelControl{GameInputApi::GameInputLabelGuide, {Standard::Gamepad::Guide, "Guide"}},
            GameInputLabelControl{GameInputApi::GameInputLabelHome, {Standard::Gamepad::Guide, "Guide"}},
            GameInputLabelControl{GameInputApi::GameInputLabelIconHome, {Standard::Gamepad::Guide, "Guide"}},
            GameInputLabelControl{GameInputApi::GameInputLabelXboxLeftStickButton, {Standard::Gamepad::LeftStickButton, "Left Stick Button"}},
            GameInputLabelControl{GameInputApi::GameInputLabelLSB, {Standard::Gamepad::LeftStickButton, "Left Stick Button"}},
            GameInputLabelControl{GameInputApi::GameInputLabelL3, {Standard::Gamepad::LeftStickButton, "Left Stick Button"}},
            GameInputLabelControl{GameInputApi::GameInputLabelXboxRightStickButton, {Standard::Gamepad::RightStickButton, "Right Stick Button"}},
            GameInputLabelControl{GameInputApi::GameInputLabelRSB, {Standard::Gamepad::RightStickButton, "Right Stick Button"}},
            GameInputLabelControl{GameInputApi::GameInputLabelR3, {Standard::Gamepad::RightStickButton, "Right Stick Button"}},
            GameInputLabelControl{GameInputApi::GameInputLabelShare, {Standard::Gamepad::Capture, "Capture"}},
        };

        constexpr std::array kGameInputTriggerAxes{
            GameInputLabelControl{GameInputApi::GameInputLabelXboxLeftTrigger, {Standard::Gamepad::LeftTrigger, "Left Trigger"}},
            GameInputLabelControl{GameInputApi::GameInputLabelLT, {Standard::Gamepad::LeftTrigger, "Left Trigger"}},
            GameInputLabelControl{GameInputApi::GameInputLabelL2, {Standard::Gamepad::LeftTrigger, "Left Trigger"}},
            GameInputLabelControl{GameInputApi::GameInputLabelXboxRightTrigger, {Standard::Gamepad::RightTrigger, "Right Trigger"}},
            GameInputLabelControl{GameInputApi::GameInputLabelRT, {Standard::Gamepad::RightTrigger, "Right Trigger"}},
            GameInputLabelControl{GameInputApi::GameInputLabelR2, {Standard::Gamepad::RightTrigger, "Right Trigger"}},
        };

        [[nodiscard]] std::optional<LabeledGamepadControl> findLabeledControl(
            GameInputApi::GameInputLabel label,
            std::span<const GameInputLabelControl> controls) noexcept
        {
            const auto found = std::find_if(
                controls.begin(),
                controls.end(),
                [label](const GameInputLabelControl &candidate)
                {
                    return candidate.first == label;
                });
            return found == controls.end() ? std::nullopt : std::optional<LabeledGamepadControl>{found->second};
        }

        void appendGameInputNativeControls(
            Types::DeviceInfo &descriptor,
            DeviceBinding &binding,
            std::string_view sourceKey,
            const GameInputApi::GameInputDeviceInfo &info)
        {
            const std::size_t axisCount = info.controllerAxisCount;
            const std::size_t buttonCount = info.controllerButtonCount;
            const std::size_t switchCount = info.controllerSwitchCount;
            // GameInput supplies each optional label pointer together with its element count.
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunsafe-buffer-usage-in-container"
#endif
            const std::span<const GameInputApi::GameInputControllerAxisInfo> axisInfo =
                info.controllerAxisInfo == nullptr ? std::span<const GameInputApi::GameInputControllerAxisInfo>{}
                                                   : std::span<const GameInputApi::GameInputControllerAxisInfo>{info.controllerAxisInfo, axisCount};
            const std::span<const GameInputApi::GameInputControllerButtonInfo> buttonInfo =
                info.controllerButtonInfo == nullptr
                    ? std::span<const GameInputApi::GameInputControllerButtonInfo>{}
                    : std::span<const GameInputApi::GameInputControllerButtonInfo>{info.controllerButtonInfo, buttonCount};
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

            for(std::size_t index = 0; index < axisCount; ++index)
            {
                const GameInputApi::GameInputLabel label = index < axisInfo.size() ? axisInfo[index].label : GameInputApi::GameInputLabelUnknown;
                const std::optional<LabeledGamepadControl> control = findLabeledControl(label, kGameInputTriggerAxes);
                appendGameInputElement(
                    descriptor,
                    binding,
                    gameInputElement(
                        control.has_value() ? std::string(control->name) : std::format("Axis {}", index + 1),
                        std::format("gameinput:axis:{}", index),
                        control.has_value() ? std::optional<Types::StandardId>{control->standard} : std::nullopt,
                        Types::ValueKind::Float32,
                        Types::ReportingMode::Absolute,
                        {component(0, "Value", numericInfo(Types::NumericStorage::Float32, 0.0F, 1.0F, Types::Unit::NormalizedByBackend))},
                        sourceKey,
                        Types::ControlCategory::Axis),
                    ElementRole::NativeAxis,
                    static_cast<std::uint32_t>(index));
            }

            for(std::size_t index = 0; index < buttonCount; ++index)
            {
                const GameInputApi::GameInputLabel label = index < buttonInfo.size() ? buttonInfo[index].label : GameInputApi::GameInputLabelUnknown;
                const std::optional<LabeledGamepadControl> control = findLabeledControl(label, kGameInputButtonControls);
                appendGameInputElement(
                    descriptor,
                    binding,
                    gameInputElement(
                        control.has_value() ? std::string(control->name) : std::format("Button {}", index + 1),
                        std::format("gameinput:button:{}", index),
                        control.has_value() ? std::optional<Types::StandardId>{control->standard} : std::nullopt,
                        Types::ValueKind::Boolean,
                        Types::ReportingMode::Absolute,
                        {},
                        sourceKey,
                        Types::ControlCategory::Button),
                    ElementRole::NativeButton,
                    static_cast<std::uint32_t>(index));
            }

            for(std::size_t index = 0; index < switchCount; ++index)
            {
                appendGameInputElement(
                    descriptor,
                    binding,
                    gameInputElement(
                        std::format("Switch {}", index + 1),
                        std::format("gameinput:switch:{}", index),
                        std::nullopt,
                        Types::ValueKind::UnsignedInteger,
                        Types::ReportingMode::Absolute,
                        {component(
                            0,
                            "Position",
                            numericInfo(Types::NumericStorage::Unsigned8, std::uint64_t{0}, std::uint64_t{8}, Types::Unit::Count))},
                        sourceKey,
                        Types::ControlCategory::Switch),
                    ElementRole::NativeSwitch,
                    static_cast<std::uint32_t>(index));
            }
        }

        void prepareGameInputScratch(GameInputDeviceState &state, const GameInputApi::GameInputDeviceInfo &info)
        {
            state.controllerAxes.resize(info.controllerAxisCount);
            state.controllerSwitches.resize(info.controllerSwitchCount);
            if(info.controllerButtonCount > state.controllerButtonCapacity)
            {
                state.controllerButtons = std::make_unique<bool[]>(info.controllerButtonCount);
                state.controllerButtonCapacity = info.controllerButtonCount;
            }
        }

        /// ------------------------------------------------------------
        /// Device lifecycle and callbacks
        /// ------------------------------------------------------------

        [[nodiscard]] OperationStatus registerGameInputDevice(
            Writer &writer,
            GameInputProviderState &provider,
            GameInputApi::IGameInputDevice *nativeDevice)
        {
            const GameInputApi::GameInputDeviceInfo *info = nullptr;
            if(FAILED(nativeDevice->GetDeviceInfo(&info)) || info == nullptr)
            {
                return status(GameWIP::Status::Types::Code::NativeFailure);
            }

            const bool controller = isControllerInput(info->supportedInput);
            const bool keyboard = hasInputKind(info->supportedInput, GameInputApi::GameInputKindKeyboard);
            const bool mouse = hasInputKind(info->supportedInput, GameInputApi::GameInputKindMouse);
            if(!controller && !keyboard && !mouse)
            {
                return {};
            }

            std::string name{};
            if(info->displayName != nullptr && info->displayName[0] != '\0')
            {
                name = info->displayName;
            }
            const bool gamepad =
                controller && (info->gamepadInfo != nullptr || hasInputKind(info->supportedInput, GameInputApi::GameInputKindGamepad));

            // Rebind a reconnecting interface by its stable path, even if GameInput supplied a new COM pointer.
            std::string persistentKey;
            std::string logicalKey;
            Types::IdentityConfidence logicalConfidence = Types::IdentityConfidence::None;
            const bool hasNativePath = info->pnpPath != nullptr && info->pnpPath[0] != '\0';
            if(hasNativePath)
            {
                const std::string nativePath(info->pnpPath);
                std::string path = nativePath;
                canonicalizeDeviceInterfacePath(path);
                persistentKey = "win32:device:path:" + path;
                const std::wstring widePath = utf8ToWide(nativePath);
                const std::string containerKey = containerPersistentKey(widePath);
                logicalKey = containerKey.empty() ? persistentKey : containerKey;
                logicalConfidence = containerKey.empty() ? Types::IdentityConfidence::ConnectionPath : Types::IdentityConfidence::DeviceUnique;
            }
            else
            {
                if(provider.nextAnonymousGameInputSource == 0)
                {
                    return status(GameWIP::Status::Types::Code::SizeLimitExceeded);
                }
                persistentKey = "gameinput:session:" + std::to_string(provider.nextAnonymousGameInputSource++);
            }

            if(DeviceBinding *existing = findNativeDevice(provider, Types::BackendKind::GameInput, nativeDevice); existing != nullptr)
            {
                const std::size_t existingIndex = static_cast<std::size_t>(existing - provider.devices.data());
                GameInputDeviceState *deviceState = gameInputStateAt(provider, existingIndex);
                if(deviceState == nullptr)
                {
                    return status(GameWIP::Status::Types::Code::NotFound);
                }
                deviceState->nativeKind = static_cast<std::uint32_t>(info->supportedInput);
                deviceState->hasGamepad = gamepad;
                prepareGameInputScratch(*deviceState, *info);
                if(!existing->connected)
                {
                    deviceState->keyboardUsageBits.fill(0);
                    deviceState->mouseHasTotals = false;
                    const OperationStatus status = writer.setSourceConnected(
                        existing->id,
                        existing->sourceBackend,
                        existing->sourcePersistentKey,
                        true,
                        Types::EventCause::Resynchronized);
                    if(!status.ok())
                    {
                        return status;
                    }
                    existing->connected = true;
                }
                return {};
            }

            if(!persistentKey.empty())
            {
                const auto existing = std::find_if(
                    provider.devices.begin(),
                    provider.devices.end(),
                    [&persistentKey](const DeviceBinding &binding)
                    {
                        return binding.sourceBackend == Types::BackendKind::GameInput && binding.sourcePersistentKey == persistentKey;
                    });
                if(existing != provider.devices.end())
                {
                    const std::size_t existingIndex = static_cast<std::size_t>(existing - provider.devices.begin());
                    GameInputDeviceState *deviceState = gameInputStateAt(provider, existingIndex);
                    if(deviceState == nullptr)
                    {
                        return status(GameWIP::Status::Types::Code::NotFound);
                    }
                    if(existing->nativeDevice != nullptr)
                    {
                        static_cast<GameInputApi::IGameInputDevice *>(existing->nativeDevice)->Release();
                    }
                    nativeDevice->AddRef();
                    existing->nativeDevice = nativeDevice;
                    deviceState->nativeKind = static_cast<std::uint32_t>(info->supportedInput);
                    deviceState->hasGamepad = gamepad;
                    prepareGameInputScratch(*deviceState, *info);
                    deviceState->keyboardUsageBits.fill(0);
                    deviceState->mouseHasTotals = false;
                    const OperationStatus status = writer.setSourceConnected(
                        existing->id,
                        existing->sourceBackend,
                        existing->sourcePersistentKey,
                        true,
                        Types::EventCause::Resynchronized);
                    if(!status.ok())
                    {
                        return status;
                    }
                    existing->connected = true;
                    return {};
                }
            }

            Types::SourceInfo source{
                .backend = Types::BackendKind::GameInput,
                .backendName = "Microsoft GameInput",
                .active = true,
                .persistentKey = persistentKey,
                .identityConfidence = hasNativePath ? Types::IdentityConfidence::ConnectionPath : Types::IdentityConfidence::None,
                .vendorId = info->vendorId == 0 ? std::nullopt : std::optional<std::uint16_t>{info->vendorId},
                .productId = info->productId == 0 ? std::nullopt : std::optional<std::uint16_t>{info->productId},
                .categories = categoriesForInput(info->supportedInput),
            };
            Types::DeviceInfo descriptor{
                .origin = Types::DeviceOrigin::Physical,
                .name = name,
                .persistentKey = logicalKey.empty() && hasNativePath ? persistentKey : logicalKey,
                .identityConfidence = logicalConfidence,
                .vendorId = source.vendorId,
                .productId = source.productId,
                .categories = source.categories,
                .connected = true,
                .sources = {source},
            };
            DeviceBinding binding{
                .categories = source.categories,
                .nativeDevice = nativeDevice,
                .connected = true,
                .sourceBackend = Types::BackendKind::GameInput,
                .sourcePersistentKey = persistentKey,
            };
            GameInputDeviceState deviceState{
                .nativeKind = static_cast<std::uint32_t>(info->supportedInput),
                .hasGamepad = gamepad,
            };
            prepareGameInputScratch(deviceState, *info);

            if(keyboard)
            {
                appendGameInputKeyboard(descriptor, binding, deviceState, persistentKey);
            }
            if(mouse)
            {
                appendGameInputMouse(descriptor, binding, persistentKey, info->mouseInfo);
            }
            if(gamepad)
            {
                appendGameInputGamepad(descriptor, binding, persistentKey);
            }
            if(controller)
            {
                appendGameInputNativeControls(descriptor, binding, persistentKey, *info);
            }

            provider.devices.reserve(provider.devices.size() + 1U);
            provider.gameInputDevices.reserve(provider.gameInputDevices.size() + 1U);
            const auto registered = writer.registerDevice(descriptor);
            if(!registered.ok())
            {
                return registered.status();
            }
            binding.id = registered.value();
            deviceState.id = binding.id;

            for(std::size_t index = 0; index < binding.elements.size(); ++index)
            {
                binding.elements[index].id = descriptor.elements[index].id;
            }

            nativeDevice->AddRef();
            provider.devices.push_back(std::move(binding));
            provider.gameInputDevices.push_back(std::move(deviceState));
            return {};
        }

        [[nodiscard]] OperationStatus disconnectGameInputDevice(
            Writer &writer,
            GameInputProviderState &provider,
            GameInputApi::IGameInputDevice *nativeDevice)
        {
            for(std::size_t deviceIndex = 0; deviceIndex < provider.devices.size(); ++deviceIndex)
            {
                DeviceBinding &binding = provider.devices[deviceIndex];
                if(binding.nativeDevice != nativeDevice || !binding.connected)
                {
                    continue;
                }

                const OperationStatus disconnectStatus =
                    writer.setSourceConnected(binding.id, binding.sourceBackend, binding.sourcePersistentKey, false, Types::EventCause::Disconnected);
                if(!disconnectStatus.ok())
                {
                    return disconnectStatus;
                }
                binding.connected = false;
                if(GameInputDeviceState *deviceState = gameInputStateAt(provider, deviceIndex); deviceState != nullptr)
                {
                    deviceState->keyboardUsageBits.fill(0);
                    deviceState->mouseHasTotals = false;
                }
            }
            return {};
        }

        void CALLBACK gameInputDeviceCallback(
            GameInputApi::GameInputCallbackToken,
            void *context,
            GameInputApi::IGameInputDevice *device,
            std::uint64_t,
            GameInputApi::GameInputDeviceStatus currentStatus,
            GameInputApi::GameInputDeviceStatus previousStatus)
        {
            auto *provider = static_cast<GameInputProviderState *>(context);
            if(provider == nullptr || device == nullptr)
            {
                return;
            }

            // Only connection transitions are consumed; ignore unrelated status changes before queueing.
            constexpr std::uint32_t kConnectionStatus = static_cast<std::uint32_t>(GameInputApi::GameInputDeviceConnected);
            if(((static_cast<std::uint32_t>(currentStatus) ^ static_cast<std::uint32_t>(previousStatus)) & kConnectionStatus) == 0)
            {
                return;
            }

            AcquireSRWLockExclusive(&provider->gameInputEventLock);
            if(provider->gameInputEventCount == provider->gameInputEvents.size())
            {
                if(provider->gameInputDroppedNotifications != std::numeric_limits<std::uint64_t>::max())
                {
                    ++provider->gameInputDroppedNotifications;
                }
                ReleaseSRWLockExclusive(&provider->gameInputEventLock);
                return;
            }

            const std::size_t tail = (provider->gameInputEventHead + provider->gameInputEventCount) % provider->gameInputEvents.size();
            device->AddRef();
            GameInputDeviceReference retainedDevice(device);
            provider->gameInputEvents[tail] = {
                .device = retainedDevice.release(),
                .currentStatus = static_cast<std::uint32_t>(currentStatus),
                .previousStatus = static_cast<std::uint32_t>(previousStatus),
            };
            ++provider->gameInputEventCount;
            ReleaseSRWLockExclusive(&provider->gameInputEventLock);
        }

        [[nodiscard]] OperationStatus registerGameInputDeviceCallback(
            GameInputProviderState &provider,
            GameInputApi::IGameInput &gameInput,
            GameInputApi::GameInputCallbackToken &token) noexcept
        {
            const HRESULT result = gameInput.RegisterDeviceCallback(
                nullptr,
                kGameInputDeviceKinds,
                kGameInputDeviceStatusFilter,
                GameInputApi::GameInputBlockingEnumeration,
                &provider,
                gameInputDeviceCallback,
                &token);
            if(FAILED(result))
            {
                return nativeStatus(static_cast<std::uint32_t>(result), GameWIP::Status::Types::NativeCodeDomain::HResult);
            }
            if(token == 0)
            {
                return OperationStatus::withDiagnostic(
                    GameWIP::Status::Types::Code::NativeFailure,
                    "GameInput registered a device callback without returning its token.");
            }
            return {};
        }

        [[nodiscard]] OperationStatus refreshGameInputEnumeration(GameInputProviderState &provider) noexcept
        {
            auto *gameInput = static_cast<GameInputApi::IGameInput *>(provider.gameInput);
            if(gameInput == nullptr)
            {
                return status(GameWIP::Status::Types::Code::NotOpen);
            }

            // Finish releasing a stopped callback before adding another registration.
            if(provider.gameInputRetiredCallbackToken != 0)
            {
                if(!gameInput->UnregisterCallback(provider.gameInputRetiredCallbackToken))
                {
                    return OperationStatus::withDiagnostic(
                        GameWIP::Status::Types::Code::NativeFailure,
                        "GameInput could not release the previous device callback during enumeration recovery.");
                }
                provider.gameInputRetiredCallbackToken = 0;
            }

            // Register the replacement before removing the active callback to avoid a notification gap.
            GameInputApi::GameInputCallbackToken replacementToken = 0;
            const OperationStatus registrationStatus = registerGameInputDeviceCallback(provider, *gameInput, replacementToken);
            if(!registrationStatus.ok())
            {
                return registrationStatus;
            }

            const GameInputApi::GameInputCallbackToken previousToken = provider.gameInputCallbackToken;
            provider.gameInputCallbackToken = replacementToken;
            provider.gameInputEnumerationPending = false;
            if(previousToken != 0 && !gameInput->UnregisterCallback(previousToken))
            {
                gameInput->StopCallback(previousToken);
                provider.gameInputRetiredCallbackToken = previousToken;
                return OperationStatus::withDiagnostic(
                    GameWIP::Status::Types::Code::NativeFailure,
                    "GameInput did not confirm replacement of the previous device callback; its context remains retained for cleanup.");
            }

            return {};
        }

        /// ------------------------------------------------------------
        /// Input state publication
        /// ------------------------------------------------------------

        [[nodiscard]] bool gamepadButton(GameInputApi::GameInputGamepadButtons buttons, GameInputApi::GameInputGamepadButtons mask) noexcept
        {
            return (static_cast<std::uint32_t>(buttons) & static_cast<std::uint32_t>(mask)) != 0;
        }

        [[nodiscard]] std::uint32_t gameInputKeyboardUsage(const GameInputApi::GameInputKeyState &key) noexcept
        {
            if(key.virtualKey == VK_PAUSE)
            {
                return 0x48;
            }

            const unsigned int scanCode = key.scanCode & 0xFFU;
            const unsigned int prefix = key.scanCode & 0xFF00U;
            const bool extended = prefix == 0xE000U || prefix == 0xE100U;
            std::uint32_t usage = keyboardUsageForScanCode(scanCode, extended, false);
            if(usage != 0 || extended || scanCode < 0x59U)
            {
                return usage;
            }

            if(key.virtualKey != 0)
            {
                const UINT mapped = MapVirtualKeyW(key.virtualKey, MAPVK_VK_TO_VSC_EX);
                if(mapped != 0)
                {
                    usage = keyboardUsageForScanCode(mapped & 0xFFU, (mapped & 0xFF00U) == 0xE000U, false);
                }
            }
            return usage;
        }

        [[nodiscard]] OperationStatus publishValue(Writer &writer, Types::ElementId id, const Types::Value &value, bool relative = false) noexcept
        {
            return writer.report(id, value, relative, {}, Types::EventCause::Reported, false);
        }

        [[nodiscard]] GameWIP::Status::Types::Status publishGameInputKeyboard(
            Writer &writer,
            DeviceBinding &binding,
            GameInputDeviceState &deviceState,
            GameInputApi::IGameInputReading &reading)
        {
            const std::uint32_t keyCount = reading.GetKeyCount();
            deviceState.keyboardKeys.resize(keyCount);
            const std::uint32_t readCount = keyCount == 0 ? 0 : reading.GetKeyState(keyCount, deviceState.keyboardKeys.data());
            if(readCount != keyCount)
            {
                writer.markDiscontinuity();
                return status(GameWIP::Status::Types::Code::NativeFailure);
            }

            std::array<std::uint64_t, 4> currentUsageBits{};
            for(std::uint32_t index = 0; index < readCount; ++index)
            {
                const std::uint32_t usage = gameInputKeyboardUsage(deviceState.keyboardKeys[index]);
                if(usage != 0 && usage < 256)
                {
                    currentUsageBits[usage / 64U] |= std::uint64_t{1} << (usage % 64U);
                }
            }

            OperationStatus firstFailure{};
            for(std::size_t wordIndex = 0; wordIndex < currentUsageBits.size(); ++wordIndex)
            {
                std::uint64_t changed = currentUsageBits[wordIndex] ^ deviceState.keyboardUsageBits[wordIndex];
                while(changed != 0)
                {
                    const unsigned int bit = static_cast<unsigned int>(std::countr_zero(changed));
                    const std::uint32_t usage = static_cast<std::uint32_t>(wordIndex * 64U + bit);
                    if(ElementBinding *element = keyboardElement(binding, deviceState, usage); element != nullptr)
                    {
                        const bool pressed = (currentUsageBits[wordIndex] & (std::uint64_t{1} << bit)) != 0;
                        const OperationStatus reportStatus = publishValue(writer, element->id, pressed);
                        if(!reportStatus.ok() && firstFailure.ok())
                        {
                            firstFailure = reportStatus;
                        }
                    }
                    changed &= changed - 1U;
                }
            }

            deviceState.keyboardUsageBits = currentUsageBits;
            return firstFailure;
        }

        [[nodiscard]] GameWIP::Status::Types::Status publishGameInputMouse(
            Writer &writer,
            DeviceBinding &binding,
            GameInputDeviceState &deviceState,
            GameInputApi::IGameInputReading &reading) noexcept
        {
            GameInputApi::GameInputMouseState mouse{};
            if(!reading.GetMouseState(&mouse))
            {
                writer.markDiscontinuity();
                return status(GameWIP::Status::Types::Code::NativeFailure);
            }

            OperationStatus firstFailure{};
            for(const GameInputMouseButtonControl &control : kMouseButtons)
            {
                if(ElementBinding *button = standardElement(binding, control.standard); button != nullptr)
                {
                    const bool pressed = (static_cast<std::uint32_t>(mouse.buttons) & static_cast<std::uint32_t>(control.button)) != 0;
                    const OperationStatus reportStatus = publishValue(writer, button->id, pressed);
                    if(!reportStatus.ok() && firstFailure.ok())
                    {
                        firstFailure = reportStatus;
                    }
                }
            }

            for(const GameInputMouseWheelTiltControl &control : kMouseWheelTiltControls)
            {
                if(ElementBinding *element = findRole(binding, control.role); element != nullptr)
                {
                    const bool active = (static_cast<std::uint32_t>(mouse.buttons) & static_cast<std::uint32_t>(control.button)) != 0;
                    const OperationStatus reportStatus = publishValue(writer, element->id, active);
                    if(!reportStatus.ok() && firstFailure.ok())
                    {
                        firstFailure = reportStatus;
                    }
                }
            }

            const bool hadPreviousTotals = deviceState.mouseHasTotals;
            std::int64_t movementX = 0;
            std::int64_t movementY = 0;
            std::int64_t wheelX = 0;
            std::int64_t wheelY = 0;
            bool countersValid = true;
            if(hadPreviousTotals)
            {
                countersValid = subtractCounter(mouse.positionX, deviceState.mouseTotals[0], movementX) &&
                                subtractCounter(mouse.positionY, deviceState.mouseTotals[1], movementY) &&
                                subtractCounter(mouse.wheelX, deviceState.mouseTotals[2], wheelX) &&
                                subtractCounter(mouse.wheelY, deviceState.mouseTotals[3], wheelY);
            }

            deviceState.mouseTotals = {mouse.positionX, mouse.positionY, mouse.wheelX, mouse.wheelY};
            deviceState.mouseHasTotals = true;
            if(!countersValid)
            {
                writer.markDiscontinuity();
                return status(GameWIP::Status::Types::Code::SizeLimitExceeded);
            }

            const std::uint32_t positionFlags = static_cast<std::uint32_t>(mouse.positions);
            if(hadPreviousTotals && (positionFlags & GameInputApi::GameInputMouseRelativePosition) != 0 && (movementX != 0 || movementY != 0))
            {
                if(ElementBinding *movement = findRole(binding, ElementRole::MouseMovement); movement != nullptr)
                {
                    const OperationStatus reportStatus = publishValue(writer, movement->id, Types::Vector2I64{movementX, movementY}, true);
                    if(!reportStatus.ok() && firstFailure.ok())
                    {
                        firstFailure = reportStatus;
                    }
                }
            }

            if((positionFlags & GameInputApi::GameInputMouseAbsolutePosition) != 0)
            {
                if(ElementBinding *position = findRole(binding, ElementRole::PointerPosition); position != nullptr)
                {
                    const OperationStatus reportStatus =
                        publishValue(writer, position->id, Types::Vector2I64{mouse.absolutePositionX, mouse.absolutePositionY});
                    if(!reportStatus.ok() && firstFailure.ok())
                    {
                        firstFailure = reportStatus;
                    }
                }
            }

            if(hadPreviousTotals && (wheelX != 0 || wheelY != 0))
            {
                if(ElementBinding *wheel = findRole(binding, ElementRole::MouseWheel); wheel != nullptr)
                {
                    const OperationStatus reportStatus = publishValue(
                        writer,
                        wheel->id,
                        Types::Vector2F32{
                            static_cast<float>(wheelY) / static_cast<float>(WHEEL_DELTA),
                            static_cast<float>(wheelX) / static_cast<float>(WHEEL_DELTA)},
                        true);
                    if(!reportStatus.ok() && firstFailure.ok())
                    {
                        firstFailure = reportStatus;
                    }
                }
            }

            return firstFailure;
        }

        [[nodiscard]] OperationStatus publishGameInputController(
            Writer &writer,
            DeviceBinding &binding,
            GameInputDeviceState &deviceState,
            GameInputApi::IGameInputReading &reading,
            GameInputApi::GameInputKind readingKinds)
        {
            OperationStatus firstFailure{};
            const auto publish = [&writer, &firstFailure](Types::ElementId id, const Types::Value &value)
            {
                const OperationStatus reportStatus = publishValue(writer, id, value);
                if(!reportStatus.ok() && firstFailure.ok())
                {
                    firstFailure = reportStatus;
                }
            };

            // Read the controller categories present in this snapshot.
            if(hasInputKind(readingKinds, GameInputApi::GameInputKindControllerAxis))
            {
                const std::uint32_t axisCount = reading.GetControllerAxisCount();
                if(axisCount != 0)
                {
                    deviceState.controllerAxes.resize(axisCount);
                    const std::uint32_t readCount = std::min(reading.GetControllerAxisState(axisCount, deviceState.controllerAxes.data()), axisCount);
                    if(readCount != axisCount)
                    {
                        writer.markDiscontinuity();
                        if(firstFailure.ok())
                        {
                            firstFailure = status(GameWIP::Status::Types::Code::NativeFailure);
                        }
                    }
                    for(const ElementBinding &element : binding.elements)
                    {
                        if(element.role == ElementRole::NativeAxis && element.nativeIndex < readCount &&
                           std::isfinite(deviceState.controllerAxes[element.nativeIndex]))
                        {
                            publish(element.id, deviceState.controllerAxes[element.nativeIndex]);
                        }
                    }
                }
            }

            if(hasInputKind(readingKinds, GameInputApi::GameInputKindControllerButton))
            {
                const std::uint32_t buttonCount = reading.GetControllerButtonCount();
                if(buttonCount != 0)
                {
                    if(buttonCount > deviceState.controllerButtonCapacity)
                    {
                        deviceState.controllerButtons = std::make_unique<bool[]>(buttonCount);
                        deviceState.controllerButtonCapacity = buttonCount;
                    }
                    const std::uint32_t readCount =
                        std::min(reading.GetControllerButtonState(buttonCount, deviceState.controllerButtons.get()), buttonCount);
                    if(readCount != buttonCount)
                    {
                        writer.markDiscontinuity();
                        if(firstFailure.ok())
                        {
                            firstFailure = status(GameWIP::Status::Types::Code::NativeFailure);
                        }
                    }
                    for(const ElementBinding &element : binding.elements)
                    {
                        if(element.role == ElementRole::NativeButton && element.nativeIndex < readCount)
                        {
                            publish(element.id, gameInputButtonStateAt(deviceState, element.nativeIndex));
                        }
                    }
                }
            }

            if(hasInputKind(readingKinds, GameInputApi::GameInputKindControllerSwitch))
            {
                const std::uint32_t switchCount = reading.GetControllerSwitchCount();
                if(switchCount != 0)
                {
                    deviceState.controllerSwitches.resize(switchCount);
                    const std::uint32_t readCount =
                        std::min(reading.GetControllerSwitchState(switchCount, deviceState.controllerSwitches.data()), switchCount);
                    if(readCount != switchCount)
                    {
                        writer.markDiscontinuity();
                        if(firstFailure.ok())
                        {
                            firstFailure = status(GameWIP::Status::Types::Code::NativeFailure);
                        }
                    }
                    for(const ElementBinding &element : binding.elements)
                    {
                        if(element.role == ElementRole::NativeSwitch && element.nativeIndex < readCount &&
                           deviceState.controllerSwitches[element.nativeIndex] >= GameInputApi::GameInputSwitchCenter &&
                           deviceState.controllerSwitches[element.nativeIndex] <= GameInputApi::GameInputSwitchUpLeft)
                        {
                            publish(element.id, static_cast<std::uint64_t>(deviceState.controllerSwitches[element.nativeIndex]));
                        }
                    }
                }
            }
            return firstFailure;
        }

        [[nodiscard]] OperationStatus publishGameInputGamepad(Writer &writer, DeviceBinding &binding, GameInputApi::IGameInputReading &reading)
        {
            GameInputApi::GameInputGamepadState gamepad{};
            if(!reading.GetGamepadState(&gamepad))
            {
                writer.markDiscontinuity();
                return status(GameWIP::Status::Types::Code::NativeFailure);
            }

            OperationStatus firstFailure{};
            const auto publish = [&writer, &firstFailure](Types::ElementId id, const Types::Value &value)
            {
                const OperationStatus reportStatus = publishValue(writer, id, value);
                if(!reportStatus.ok() && firstFailure.ok())
                {
                    firstFailure = reportStatus;
                }
            };

            // Map the standardized gamepad buttons.
            constexpr std::array<std::pair<GameInputApi::GameInputGamepadButtons, Types::StandardId>, 14> buttonMap{{
                {GameInputApi::GameInputGamepadA, Standard::Gamepad::South},
                {GameInputApi::GameInputGamepadB, Standard::Gamepad::East},
                {GameInputApi::GameInputGamepadX, Standard::Gamepad::West},
                {GameInputApi::GameInputGamepadY, Standard::Gamepad::North},
                {GameInputApi::GameInputGamepadDPadUp, Standard::Gamepad::DpadUp},
                {GameInputApi::GameInputGamepadDPadDown, Standard::Gamepad::DpadDown},
                {GameInputApi::GameInputGamepadDPadLeft, Standard::Gamepad::DpadLeft},
                {GameInputApi::GameInputGamepadDPadRight, Standard::Gamepad::DpadRight},
                {GameInputApi::GameInputGamepadLeftShoulder, Standard::Gamepad::LeftShoulder},
                {GameInputApi::GameInputGamepadRightShoulder, Standard::Gamepad::RightShoulder},
                {GameInputApi::GameInputGamepadMenu, Standard::Gamepad::Start},
                {GameInputApi::GameInputGamepadView, Standard::Gamepad::Back},
                {GameInputApi::GameInputGamepadLeftThumbstick, Standard::Gamepad::LeftStickButton},
                {GameInputApi::GameInputGamepadRightThumbstick, Standard::Gamepad::RightStickButton},
            }};

            for(const auto &[mask, standard] : buttonMap)
            {
                if(ElementBinding *button = standardElement(binding, standard); button != nullptr)
                {
                    publish(button->id, gamepadButton(gamepad.buttons, mask));
                }
            }

            // Publish paired sticks and normalized triggers.
            if(ElementBinding *leftStick = findRole(binding, ElementRole::LeftStick); leftStick != nullptr)
            {
                publish(leftStick->id, Types::Vector2F32{gamepad.leftThumbstickX, gamepad.leftThumbstickY});
            }

            if(ElementBinding *rightStick = findRole(binding, ElementRole::RightStick); rightStick != nullptr)
            {
                publish(rightStick->id, Types::Vector2F32{gamepad.rightThumbstickX, gamepad.rightThumbstickY});
            }

            if(ElementBinding *leftTrigger = standardElement(binding, Standard::Gamepad::LeftTrigger); leftTrigger != nullptr)
            {
                publish(leftTrigger->id, std::clamp(gamepad.leftTrigger, 0.0F, 1.0F));
            }

            if(ElementBinding *rightTrigger = standardElement(binding, Standard::Gamepad::RightTrigger); rightTrigger != nullptr)
            {
                publish(rightTrigger->id, std::clamp(gamepad.rightTrigger, 0.0F, 1.0F));
            }
            return firstFailure;
        }
    } // namespace

    /// ------------------------------------------------------------
    /// Provider lifecycle
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Status initializeGameInput(GameInputProviderState &provider, Writer &writer) noexcept
    {
        // Load GameInput from the system directory and resolve a supported entry point.
        HMODULE module = LoadLibraryExW(L"GameInput.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(module == nullptr)
        {
            return status(GameWIP::Status::Types::Code::Unsupported);
        }
        ModuleReference moduleReference(module);

        GameInputApi::IGameInput *nativeGameInput = nullptr;
        HRESULT result = E_NOTIMPL;

        const GameInputInitializeFunction initialize =
            GameWIP::Base::Platform::Win32::loadProcedure<GameInputInitializeFunction>(module, "GameInputInitialize");
        if(initialize != nullptr)
        {
            result = initialize(GameInputApi::IID_IGameInput, reinterpret_cast<void **>(&nativeGameInput));
        }
        else
        {
            const GameInputCreateFunction create = GameWIP::Base::Platform::Win32::loadProcedure<GameInputCreateFunction>(module, "GameInputCreate");
            if(create == nullptr)
            {
                return status(GameWIP::Status::Types::Code::Unsupported);
            }

            IUnknown *nativeLegacy = nullptr;
            result = create(reinterpret_cast<void **>(&nativeLegacy));
            InterfaceReference<IUnknown> legacy(nativeLegacy);
            if(SUCCEEDED(result) && legacy != nullptr)
            {
                result = legacy->QueryInterface(GameInputApi::IID_IGameInput, reinterpret_cast<void **>(&nativeGameInput));
            }
            else if(SUCCEEDED(result))
            {
                result = E_FAIL;
            }
        }

        InterfaceReference<GameInputApi::IGameInput> gameInput(nativeGameInput);
        if(FAILED(result) || gameInput == nullptr)
        {
            return nativeStatus(static_cast<std::uint32_t>(FAILED(result) ? result : E_FAIL), GameWIP::Status::Types::NativeCodeDomain::HResult);
        }

        // Register controller-capable devices, then consume the initial notifications.
        const OperationStatus callbackStatus = registerGameInputDeviceCallback(provider, *gameInput, provider.gameInputCallbackToken);
        if(!callbackStatus.ok())
        {
            return callbackStatus;
        }

        provider.gameInputModule = moduleReference.release();
        provider.gameInput = gameInput.release();
        provider.gameInputEnabled = true;
        const GameWIP::Status::Types::Status initialPoll = pollGameInput(provider, writer);
        if(initialPoll.code() == GameWIP::Status::Types::Code::OutOfMemory)
        {
            return initialPoll;
        }
        if(!initialPoll.ok())
        {
            writer.recordBackendFailure(Types::BackendKind::GameInput, initialPoll, "Initial GameInput poll failed");
        }
        return {};
    }

    GameWIP::Status::Types::Status shutdownGameInput(GameInputProviderState &provider) noexcept
    {
        // Stop callbacks before releasing queued and registered device references.
        auto *gameInput = static_cast<GameInputApi::IGameInput *>(provider.gameInput);
        bool callbackCleanupFailed = false;
        if(gameInput == nullptr && (provider.gameInputCallbackToken != 0 || provider.gameInputRetiredCallbackToken != 0))
        {
            return OperationStatus::withDiagnostic(
                GameWIP::Status::Types::Code::NativeFailure,
                "GameInput callback tokens remain without their owning interface; provider state remains retained for a retry.");
        }
        if(gameInput != nullptr)
        {
            const auto unregisterCallback = [gameInput, &callbackCleanupFailed](std::uint64_t &token)
            {
                if(token == 0)
                {
                    return;
                }
                if(!gameInput->UnregisterCallback(token))
                {
                    gameInput->StopCallback(token);
                    callbackCleanupFailed = true;
                    return;
                }
                token = 0;
            };

            unregisterCallback(provider.gameInputCallbackToken);
            unregisterCallback(provider.gameInputRetiredCallbackToken);
        }
        if(callbackCleanupFailed)
        {
            return OperationStatus::withDiagnostic(
                GameWIP::Status::Types::Code::NativeFailure,
                "GameInput did not confirm callback unregistration; provider state remains retained for a retry.");
        }

        // Drain callback notifications retained by the provider.
        std::array<GameInputDeviceReference, GameInputProviderState::kGameInputEventCapacity> queuedDevices{};
        std::size_t queuedDeviceCount = 0;

        AcquireSRWLockExclusive(&provider.gameInputEventLock);
        while(provider.gameInputEventCount != 0)
        {
            queuedDevices[queuedDeviceCount++].reset(
                static_cast<GameInputApi::IGameInputDevice *>(provider.gameInputEvents[provider.gameInputEventHead].device));
            provider.gameInputEvents[provider.gameInputEventHead].device = nullptr;
            provider.gameInputEventHead = (provider.gameInputEventHead + 1) % provider.gameInputEvents.size();
            --provider.gameInputEventCount;
        }
        provider.gameInputEventHead = 0;
        provider.gameInputDroppedNotifications = 0;
        ReleaseSRWLockExclusive(&provider.gameInputEventLock);

        for(std::size_t index = 0; index < queuedDeviceCount; ++index)
        {
            queuedDevices[index].reset();
        }

        // Release native device references before the provider interface.
        for(DeviceBinding &binding : provider.devices)
        {
            if(binding.nativeDevice != nullptr)
            {
                static_cast<GameInputApi::IGameInputDevice *>(binding.nativeDevice)->Release();
                binding.nativeDevice = nullptr;
            }
        }

        if(gameInput != nullptr)
        {
            gameInput->Release();
        }

        if(provider.gameInputModule != nullptr)
        {
            FreeLibrary(provider.gameInputModule);
        }
        provider.gameInput = nullptr;
        provider.gameInputModule = nullptr;
        provider.gameInputCallbackToken = 0;
        provider.gameInputRetiredCallbackToken = 0;
        provider.gameInputEnabled = false;
        provider.gameInputEnumerationPending = false;
        return {};
    }

    GameWIP::Status::Types::Status pollGameInput(GameInputProviderState &provider, Writer &writer) noexcept
    {
        if(provider.gameInput == nullptr)
        {
            return status(GameWIP::Status::Types::Code::Unsupported);
        }

        try
        {
            // Move callback notifications to local storage before processing them.
            std::array<GameInputProviderState::GameInputDeviceEvent, GameInputProviderState::kGameInputEventCapacity> events{};
            std::array<GameInputDeviceReference, GameInputProviderState::kGameInputEventCapacity> eventDevices{};
            std::size_t eventCount = 0;
            std::uint64_t droppedNotifications = 0;
            GameWIP::Status::Types::Status firstFailure{};

            // Snapshot notifications while holding the callback lock.
            {
                AcquireSRWLockExclusive(&provider.gameInputEventLock);
                eventCount = provider.gameInputEventCount;
                droppedNotifications = provider.gameInputDroppedNotifications;
                for(std::size_t index = 0; index < eventCount; ++index)
                {
                    events[index] = provider.gameInputEvents[provider.gameInputEventHead];
                    eventDevices[index].reset(static_cast<GameInputApi::IGameInputDevice *>(events[index].device));
                    provider.gameInputEvents[provider.gameInputEventHead].device = nullptr;
                    provider.gameInputEventHead = (provider.gameInputEventHead + 1) % provider.gameInputEvents.size();
                }
                provider.gameInputEventCount = 0;
                provider.gameInputDroppedNotifications = 0;
                ReleaseSRWLockExclusive(&provider.gameInputEventLock);
            }

            if(droppedNotifications != 0)
            {
                writer.recordDroppedObservations(droppedNotifications);
                provider.gameInputEnumerationPending = true;
            }

            // Apply arrivals and removals before polling current device state.
            {
                for(std::size_t index = 0; index < eventCount; ++index)
                {
                    GameInputApi::IGameInputDevice *device = eventDevices[index].get();
                    if(device == nullptr)
                    {
                        continue;
                    }

                    const bool connected = (events[index].currentStatus & static_cast<std::uint32_t>(GameInputApi::GameInputDeviceConnected)) != 0;
                    const bool wasConnected =
                        (events[index].previousStatus & static_cast<std::uint32_t>(GameInputApi::GameInputDeviceConnected)) != 0;
                    if(connected)
                    {
                        const OperationStatus registrationStatus = registerGameInputDevice(writer, provider, device);
                        if(!registrationStatus.ok() && firstFailure.ok())
                        {
                            firstFailure = registrationStatus;
                        }
                        if(!registrationStatus.ok())
                        {
                            provider.gameInputEnumerationPending = true;
                        }
                    }
                    else if(wasConnected)
                    {
                        const OperationStatus disconnectStatus = disconnectGameInputDevice(writer, provider, device);
                        if(!disconnectStatus.ok() && firstFailure.ok())
                        {
                            firstFailure = disconnectStatus;
                        }
                        if(!disconnectStatus.ok())
                        {
                            provider.gameInputEnumerationPending = true;
                        }
                    }
                    eventDevices[index].reset();
                }
            }

            // Device-status polling is a recovery path for lost or unapplied callbacks, not a per-frame query.
            const bool verifyDeviceStatus = provider.gameInputEnumerationPending;

            // Read current device snapshots and publish their available controls.
            auto *gameInput = static_cast<GameInputApi::IGameInput *>(provider.gameInput);
            constexpr std::array<GameInputApi::GameInputKind, 6> kReadingKinds{
                GameInputApi::GameInputKindControllerAxis,
                GameInputApi::GameInputKindControllerButton,
                GameInputApi::GameInputKindControllerSwitch,
                GameInputApi::GameInputKindGamepad,
                GameInputApi::GameInputKindKeyboard,
                GameInputApi::GameInputKindMouse,
            };
            for(std::size_t deviceIndex = 0; deviceIndex < provider.devices.size(); ++deviceIndex)
            {
                DeviceBinding &binding = provider.devices[deviceIndex];
                if(!binding.connected || binding.nativeDevice == nullptr)
                {
                    continue;
                }

                GameInputDeviceState *deviceState = gameInputStateAt(provider, deviceIndex);
                if(deviceState == nullptr)
                {
                    writer.markDiscontinuity();
                    if(firstFailure.ok())
                    {
                        firstFailure = status(GameWIP::Status::Types::Code::NotFound);
                    }
                    continue;
                }

                auto *device = static_cast<GameInputApi::IGameInputDevice *>(binding.nativeDevice);
                if(verifyDeviceStatus)
                {
                    const std::uint32_t deviceStatus = device->GetDeviceStatus();
                    if((deviceStatus & GameInputApi::GameInputDeviceConnected) == 0)
                    {
                        const OperationStatus disconnectStatus = writer.setSourceConnected(
                            binding.id,
                            binding.sourceBackend,
                            binding.sourcePersistentKey,
                            false,
                            Types::EventCause::Disconnected);
                        if(!disconnectStatus.ok() && firstFailure.ok())
                        {
                            firstFailure = disconnectStatus;
                        }
                        if(disconnectStatus.ok())
                        {
                            binding.connected = false;
                            deviceState->keyboardUsageBits.fill(0);
                            deviceState->mouseHasTotals = false;
                        }
                        continue;
                    }
                }

                const auto inputKinds = static_cast<GameInputApi::GameInputKind>(deviceState->nativeKind);
                const std::uint32_t supportedKinds = static_cast<std::uint32_t>(inputKinds);
                std::uint32_t processedKinds = 0;
                for(const GameInputApi::GameInputKind requestedKind : kReadingKinds)
                {
                    const std::uint32_t requestedMask = static_cast<std::uint32_t>(requestedKind);
                    if((supportedKinds & requestedMask) == 0 || (processedKinds & requestedMask) != 0)
                    {
                        continue;
                    }

                    GameInputApi::IGameInputReading *nativeReading = nullptr;
                    const HRESULT result = gameInput->GetCurrentReading(requestedKind, device, &nativeReading);
                    GameInputReadingReference reading(nativeReading);
                    if(FAILED(result) || reading == nullptr)
                    {
                        // A missing snapshot does not prove that the device disconnected.
                        if(result != GameInputApi::GAMEINPUT_E_READING_NOT_FOUND)
                        {
                            writer.markDiscontinuity();
                            if(firstFailure.ok())
                            {
                                const HRESULT failureCode = FAILED(result) ? result : E_FAIL;
                                firstFailure =
                                    nativeStatus(static_cast<std::uint32_t>(failureCode), GameWIP::Status::Types::NativeCodeDomain::HResult);
                            }
                        }
                        continue;
                    }

                    const GameInputApi::GameInputKind readingKinds = reading->GetInputKind();
                    if(!hasInputKind(readingKinds, requestedKind))
                    {
                        writer.markDiscontinuity();
                        if(firstFailure.ok())
                        {
                            firstFailure = status(GameWIP::Status::Types::Code::InvalidData);
                        }
                        continue;
                    }

                    processedKinds |= static_cast<std::uint32_t>(readingKinds) & supportedKinds;

                    // Publish each category present in this reading.
                    if(deviceState->hasGamepad && hasInputKind(readingKinds, GameInputApi::GameInputKindGamepad))
                    {
                        const OperationStatus gamepadStatus = publishGameInputGamepad(writer, binding, *reading);
                        if(!gamepadStatus.ok() && firstFailure.ok())
                        {
                            firstFailure = gamepadStatus;
                        }
                    }

                    if(isControllerInput(inputKinds) && hasInputKind(readingKinds, GameInputApi::GameInputKindController))
                    {
                        const OperationStatus controllerStatus = publishGameInputController(writer, binding, *deviceState, *reading, readingKinds);
                        if(!controllerStatus.ok() && firstFailure.ok())
                        {
                            firstFailure = controllerStatus;
                        }
                    }

                    if(hasInputKind(readingKinds, GameInputApi::GameInputKindKeyboard))
                    {
                        const OperationStatus keyboardStatus = publishGameInputKeyboard(writer, binding, *deviceState, *reading);
                        if(!keyboardStatus.ok() && firstFailure.ok())
                        {
                            firstFailure = keyboardStatus;
                        }
                    }

                    if(hasInputKind(readingKinds, GameInputApi::GameInputKindMouse))
                    {
                        const OperationStatus mouseStatus = publishGameInputMouse(writer, binding, *deviceState, *reading);
                        if(!mouseStatus.ok() && firstFailure.ok())
                        {
                            firstFailure = mouseStatus;
                        }
                    }
                }
            }

            // Re-enumerate after a bounded callback queue overflow so missed arrivals are recovered.
            if(provider.gameInputEnumerationPending)
            {
                const OperationStatus enumerationStatus = refreshGameInputEnumeration(provider);
                if(!enumerationStatus.ok() && firstFailure.ok())
                {
                    firstFailure = enumerationStatus;
                }
            }

            return firstFailure;
        }
        catch(const std::bad_alloc &)
        {
            return status(GameWIP::Status::Types::Code::OutOfMemory);
        }
    }

    namespace
    {
        [[nodiscard]] GameWIP::Status::Types::Status captureGameInputProvider(Internal::BackendWriter &writer, void *context) noexcept
        {
            auto *provider = static_cast<GameInputProviderState *>(context);
            return provider == nullptr ? status(GameWIP::Status::Types::Code::InvalidArgument) : pollGameInput(*provider, writer);
        }

        GameWIP::Status::Types::Status stopGameInputProvider(void *context) noexcept
        {
            auto *provider = static_cast<GameInputProviderState *>(context);
            return provider == nullptr ? GameWIP::Status::Types::Status{} : shutdownGameInput(*provider);
        }
    } // namespace

    GameWIP::Status::Types::Status registerGameInputProvider(Internal::SystemState &state) noexcept
    {
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Status;

        try
        {
            auto provider = std::make_shared<GameInputProviderState>();
            const auto registration = Internal::registerProvider(
                state,
                GameWIP::Input::Internal::Backends::Hooks{
                    .capture = &captureGameInputProvider,
                    .stop = &stopGameInputProvider,
                    .backend = Types::BackendKind::GameInput,
                    .priorities = Internal::Backends::GameInput::Win32::kPriorities,
                    .failureContext = "GameInput capture failed",
                    .context = provider.get(),
                },
                provider);
            if(!registration.ok())
            {
                return registration.status();
            }

            Internal::BackendWriter writer{state};
            const Status initialization = initializeGameInput(*provider, writer);
            if(!initialization.ok())
            {
                const Status shutdownStatus = shutdownGameInput(*provider);
                if(shutdownStatus.ok())
                {
                    const Status unregisterStatus = Internal::unregisterProvider(state, registration.value());
                    if(!unregisterStatus.ok())
                    {
                        return unregisterStatus;
                    }
                }
                if(!shutdownStatus.ok())
                {
                    return shutdownStatus;
                }
                return initialization;
            }

            return Internal::setBackendStatus(state, Types::BackendKind::GameInput, Types::BackendStatus::Enabled);
        }
        catch(const std::bad_alloc &)
        {
            return Status(Code::OutOfMemory);
        }
    }
} // namespace GameWIP::Input::Platform::Win32
