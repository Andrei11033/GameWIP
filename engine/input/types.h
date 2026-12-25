/// @file types.h
/// @brief Portable, generic device-element vocabulary for GameWIP Input.
#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

/// @brief Public passive data types shared by the GameWIP Input API.
namespace GameWIP::Input::Types
{
    /// ------------------------------------------------------------
    /// Session identities
    /// ------------------------------------------------------------

    /// @brief Runtime identity for one device in one open session.
    /// @details Runtime IDs are opaque lookup tokens valid only for the open session. Use persistent keys or control identities for bindings.
    struct DeviceId
    {
        std::uint64_t instance = 0;   ///< System-lifetime identity.
        std::uint32_t slot = 0;       ///< Device slot within the open session.
        std::uint32_t generation = 0; ///< Generation for slot reuse.

        /// @brief Reports whether this ID can identify a live or historical device.
        /// @return `true` when the instance and generation are nonzero.
        [[nodiscard]] constexpr bool isValid() const noexcept
        {
            return instance != 0 && generation != 0;
        }

        friend constexpr bool operator==(DeviceId, DeviceId) noexcept = default;
    };

    /// @brief Runtime identity for one element in one device.
    /// @details The device portion identifies the owning device; slot and generation identify the element within that device lifetime.
    struct ElementId
    {
        DeviceId device{};            ///< Owning device identity.
        std::uint32_t slot = 0;       ///< Element slot within the device lifetime.
        std::uint32_t generation = 0; ///< Generation for slot reuse.

        /// @brief Reports whether this ID can identify an element.
        /// @return `true` when the device and element generation are valid.
        [[nodiscard]] constexpr bool isValid() const noexcept
        {
            return device.isValid() && generation != 0;
        }

        friend constexpr bool operator==(ElementId, ElementId) noexcept = default;
    };

    /// @brief Compact identity for one decoder registered with a System.
    /// @details IDs are assigned in registration order and remain stable for that System's lifetime. They are not persistent identifiers.
    struct DecoderId
    {
        std::uint16_t value = 0; ///< Nonzero registration identity; zero is invalid.

        /// @brief Reports whether this ID identifies a registered decoder.
        [[nodiscard]] constexpr bool isValid() const noexcept
        {
            return value != 0;
        }

        friend constexpr bool operator==(DecoderId, DecoderId) noexcept = default;
    };

    /// @brief Runtime identity for one numeric component of an element.
    struct ComponentId
    {
        ElementId element{};    ///< Owning element identity.
        std::uint8_t index = 0; ///< Zero-based component index.

        friend constexpr bool operator==(ComponentId, ComponentId) noexcept = default;
    };

    /// ------------------------------------------------------------
    /// Text and spatial identities
    /// ------------------------------------------------------------

    /// @brief Runtime identity for one window-bound Input surface.
    struct SurfaceId
    {
        std::uint64_t value = 0; ///< Nonzero runtime surface identity.

        /// @brief Reports whether this ID identifies a surface.
        /// @return `true` when the ID is nonzero.
        [[nodiscard]] constexpr bool isValid() const noexcept
        {
            return value != 0;
        }

        friend constexpr bool operator==(SurfaceId, SurfaceId) noexcept = default;
    };

    /// @brief Runtime identity for a spatial reference space.
    struct SpaceId
    {
        std::uint64_t value = 0; ///< Nonzero runtime reference-space identity.

        friend constexpr bool operator==(SpaceId, SpaceId) noexcept = default;
    };

    /// ------------------------------------------------------------
    /// Typed observations
    /// ------------------------------------------------------------

    /// @brief Two-component value used for typed input observations.
    /// @tparam T Component storage type.
    template <typename T> struct Vector2
    {
        T x{}; ///< First component.
        T y{}; ///< Second component.

        friend constexpr bool operator==(Vector2, Vector2) noexcept = default;
    };

    /// @brief Three-component value used for typed input observations.
    /// @tparam T Component storage type.
    template <typename T> struct Vector3
    {
        T x{}; ///< First component.
        T y{}; ///< Second component.
        T z{}; ///< Third component.

        friend constexpr bool operator==(Vector3, Vector3) noexcept = default;
    };

    /// @brief Four-component quaternion value used for orientation observations.
    /// @tparam T Component storage type.
    template <typename T> struct Quaternion
    {
        T x{}; ///< X component.
        T y{}; ///< Y component.
        T z{}; ///< Z component.
        T w{}; ///< W component.

        friend constexpr bool operator==(Quaternion, Quaternion) noexcept = default;
    };

    using Vector2I64 = Vector2<std::int64_t>;  ///< Two signed 64-bit components.
    using Vector2U64 = Vector2<std::uint64_t>; ///< Two unsigned 64-bit components.
    using Vector2F32 = Vector2<float>;         ///< Two 32-bit floating-point components.
    using Vector2F64 = Vector2<double>;        ///< Two 64-bit floating-point components.
    using Vector3I64 = Vector3<std::int64_t>;  ///< Three signed 64-bit components.
    using Vector3U64 = Vector3<std::uint64_t>; ///< Three unsigned 64-bit components.
    using Vector3F32 = Vector3<float>;         ///< Three 32-bit floating-point components.
    using Vector3F64 = Vector3<double>;        ///< Three 64-bit floating-point components.
    using QuaternionF32 = Quaternion<float>;   ///< 32-bit floating-point quaternion.
    using QuaternionF64 = Quaternion<double>;  ///< 64-bit floating-point quaternion.

    /// @brief A coherent spatial observation with independently valid parts.
    struct Spatial
    {
        // Observation values and reference space
        Vector3F64 position{};       ///< Position in referenceSpace when positionValid is true.
        QuaternionF64 orientation{}; ///< Orientation in referenceSpace when orientationValid is true.
        SpaceId referenceSpace{};    ///< Space in which valid spatial values are expressed.

        // Validity and tracking state
        bool positionValid = false;      ///< Whether position contains a valid observation.
        bool orientationValid = false;   ///< Whether orientation contains a valid observation.
        bool positionTracked = false;    ///< Whether position is actively tracked rather than inferred.
        bool orientationTracked = false; ///< Whether orientation is actively tracked rather than inferred.

        friend constexpr bool operator==(Spatial, Spatial) noexcept = default;
    };

    /// @brief Numeric scalar returned by component queries.
    using Scalar = std::variant<std::int64_t, std::uint64_t, float, double>;

    /// ------------------------------------------------------------
    /// Value representation
    /// ------------------------------------------------------------

    /// @brief Typed value carried by an element state or event.
    /// @details The alternative index is intentionally kept in lockstep with ValueKind. A monostate represents no value.
    // The aliases and ValueKind enumerators deliberately share names so that
    // metadata, diagnostics, and source code use one vocabulary for a value's
    // storage type.
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wshadow"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wshadow"
#endif
    using Value = std::variant<
        std::monostate,
        bool,
        std::int64_t,
        std::uint64_t,
        float,
        double,
        Vector2I64,
        Vector2U64,
        Vector2F32,
        Vector2F64,
        Vector3I64,
        Vector3U64,
        Vector3F32,
        Vector3F64,
        QuaternionF32,
        QuaternionF64,
        Spatial>;

    /// @brief Public value alternatives supported by the generic input contract.
    enum class ValueKind : std::uint8_t
    {
        None,            ///< No typed value.
        Boolean,         ///< Boolean state or per-report signal sample.
        SignedInteger,   ///< Signed 64-bit integer.
        UnsignedInteger, ///< Unsigned 64-bit integer.
        Float32,         ///< 32-bit floating-point scalar.
        Float64,         ///< 64-bit floating-point scalar.
        Vector2I64,      ///< Two signed 64-bit components.
        Vector2U64,      ///< Two unsigned 64-bit components.
        Vector2F32,      ///< Two 32-bit floating-point components.
        Vector2F64,      ///< Two 64-bit floating-point components.
        Vector3I64,      ///< Three signed 64-bit components.
        Vector3U64,      ///< Three unsigned 64-bit components.
        Vector3F32,      ///< Three 32-bit floating-point components.
        Vector3F64,      ///< Three 64-bit floating-point components.
        QuaternionF32,   ///< 32-bit floating-point quaternion.
        QuaternionF64,   ///< 64-bit floating-point quaternion.
        Spatial          ///< Spatial observation.
    };

    static_assert(std::variant_size_v<Value> == static_cast<std::size_t>(ValueKind::Spatial) + 1);

    /// @brief Returns the number of value components represented by a ValueKind.
    /// @details Boolean and None have no numeric components. Spatial has three position and four orientation components.
    [[nodiscard]] constexpr std::size_t componentCount(ValueKind kind) noexcept
    {
        switch(kind)
        {
        case ValueKind::SignedInteger:
        case ValueKind::UnsignedInteger:
        case ValueKind::Float32:
        case ValueKind::Float64:
            return 1;
        case ValueKind::Vector2I64:
        case ValueKind::Vector2U64:
        case ValueKind::Vector2F32:
        case ValueKind::Vector2F64:
            return 2;
        case ValueKind::Vector3I64:
        case ValueKind::Vector3U64:
        case ValueKind::Vector3F32:
        case ValueKind::Vector3F64:
            return 3;
        case ValueKind::QuaternionF32:
        case ValueKind::QuaternionF64:
            return 4;
        case ValueKind::Spatial:
            return 7;
        case ValueKind::None:
        case ValueKind::Boolean:
            return 0;
        }
        return 0;
    }
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

    /// @brief Describes whether a value replaces state or reports relative input.
    enum class ReportingMode : std::uint8_t
    {
        Absolute, ///< Value is the current state.
        Relative  ///< Numeric values are per-frame deltas; Boolean report samples are retained across frames.
    };

    /// ------------------------------------------------------------
    /// Value and source metadata
    /// ------------------------------------------------------------

    /// @brief Unit metadata for numeric values.
    enum class Unit : std::uint8_t
    {
        Unspecified,           ///< Backend did not provide a unit.
        Count,                 ///< Dimensionless count.
        Pixel,                 ///< Screen or surface pixel.
        Metre,                 ///< Metre.
        Radian,                ///< Radian.
        Degree,                ///< Degree.
        Second,                ///< Second.
        MetrePerSecond,        ///< Metre per second.
        MetrePerSecondSquared, ///< Metre per second squared.
        RadianPerSecond,       ///< Radian per second.
        DegreePerSecond,       ///< Degree per second.
        Tesla,                 ///< Tesla.
        Newton,                ///< Newton.
        NormalizedByBackend,   ///< Backend-defined normalized range.
        Percent                ///< Percentage from zero to one hundred.
    };

    /// @brief Quality of the most recent element observation.
    enum class ValueValidity : std::uint8_t
    {
        Unknown,    ///< No observation has been published.
        Valid,      ///< The value is current and usable.
        Stale,      ///< The value is retained but older than the source contract allows.
        Unavailable ///< The source cannot currently provide the value.
    };

    /// @brief Origin category for a device descriptor.
    enum class DeviceOrigin : std::uint8_t
    {
        Physical,              ///< Physical hardware.
        Virtual,               ///< Software-created or emulated device.
        OperatingSystemService ///< Operating-system input service.
    };

    /// @brief Known capabilities of an input device or source.
    /// @details Categories are optional and may be combined.
    /// Mouse describes mouse-style controls; Pointer describes absolute pointer input.
    enum class DeviceCategory : std::uint8_t
    {
        None = 0,
        Keyboard = 1U << 0U,
        Pointer = 1U << 1U, ///< Absolute pointer position, such as a window cursor.
        GameController = 1U << 2U,
        TouchSurface = 1U << 3U,
        Sensor = 1U << 4U,
        Pen = 1U << 5U,
        Mouse = 1U << 6U ///< Mouse-style movement, wheel, and button controls.
    };

    [[nodiscard]] constexpr DeviceCategory operator|(DeviceCategory left, DeviceCategory right) noexcept
    {
        return static_cast<DeviceCategory>(static_cast<std::uint8_t>(left) | static_cast<std::uint8_t>(right));
    }

    [[nodiscard]] constexpr DeviceCategory operator&(DeviceCategory left, DeviceCategory right) noexcept
    {
        return static_cast<DeviceCategory>(static_cast<std::uint8_t>(left) & static_cast<std::uint8_t>(right));
    }

    constexpr DeviceCategory &operator|=(DeviceCategory &left, DeviceCategory right) noexcept
    {
        left = left | right;
        return left;
    }

    /// @brief Reports whether a capability is present in a category set.
    [[nodiscard]] constexpr bool hasCategory(DeviceCategory categories, DeviceCategory category) noexcept
    {
        return (categories & category) == category && category != DeviceCategory::None;
    }

    /// ------------------------------------------------------------
    /// Control categories
    /// ------------------------------------------------------------

    /// @brief Broad semantic classification for one control.
    /// @details Categories are optional binding hints. They may be combined and do not change a control's identity or value.
    enum class ControlCategory : std::uint16_t
    {
        None = 0,
        Key = 1U << 0U,
        Button = 1U << 1U,
        Axis = 1U << 2U,
        Slider = 1U << 3U,
        Hat = 1U << 4U,
        Dial = 1U << 5U,
        Wheel = 1U << 6U,
        Touch = 1U << 7U,
        Sensor = 1U << 8U,
        Pointer = 1U << 9U,
        Switch = 1U << 10U
    };

    [[nodiscard]] constexpr ControlCategory operator|(ControlCategory left, ControlCategory right) noexcept
    {
        return static_cast<ControlCategory>(static_cast<std::uint16_t>(left) | static_cast<std::uint16_t>(right));
    }

    [[nodiscard]] constexpr ControlCategory operator&(ControlCategory left, ControlCategory right) noexcept
    {
        return static_cast<ControlCategory>(static_cast<std::uint16_t>(left) & static_cast<std::uint16_t>(right));
    }

    constexpr ControlCategory &operator|=(ControlCategory &left, ControlCategory right) noexcept
    {
        left = left | right;
        return left;
    }

    /// @brief Reports whether a control category is present in a category set.
    [[nodiscard]] constexpr bool hasCategory(ControlCategory categories, ControlCategory category) noexcept
    {
        return category != ControlCategory::None && (categories & category) == category;
    }

    /// @brief Reports whether a control category mask contains only defined flags.
    [[nodiscard]] constexpr bool validControlCategories(ControlCategory categories) noexcept
    {
        constexpr std::uint32_t knownCategories = (1U << 11U) - 1U;
        const std::uint32_t categoryMask = static_cast<std::uint32_t>(categories);
        return (categoryMask & ~knownCategories) == 0;
    }

    /// @brief Normalized control class used for generic binding filters.
    enum class ControlKind : std::uint8_t
    {
        Unknown,  ///< The descriptor cannot classify this control reliably.
        Button,   ///< A digital control such as a key or button.
        Axis,     ///< A continuous or relative numeric control.
        Switch,   ///< A discrete multi-position control.
        HatSwitch ///< A directional hat control.
    };

    /// @brief Infers a generic control class from known descriptor categories.
    /// @details Value representation alone is not enough to classify a control.
    [[nodiscard]] constexpr ControlKind controlKindFromCategories(ControlCategory categories) noexcept
    {
        const bool button = hasCategory(categories, ControlCategory::Key) || hasCategory(categories, ControlCategory::Button);
        const bool axis = hasCategory(categories, ControlCategory::Axis) || hasCategory(categories, ControlCategory::Slider) ||
                          hasCategory(categories, ControlCategory::Dial) || hasCategory(categories, ControlCategory::Wheel);
        const bool hat = hasCategory(categories, ControlCategory::Hat);
        const bool discreteSwitch = hasCategory(categories, ControlCategory::Switch);
        const unsigned int classCount = static_cast<unsigned int>(button) + static_cast<unsigned int>(axis) + static_cast<unsigned int>(hat) +
                                        static_cast<unsigned int>(discreteSwitch);

        if(classCount != 1)
        {
            return ControlKind::Unknown;
        }

        if(button)
        {
            return ControlKind::Button;
        }
        if(axis)
        {
            return ControlKind::Axis;
        }
        return hat ? ControlKind::HatSwitch : ControlKind::Switch;
    }

    /// @brief Reports whether a generic control class value is defined.
    [[nodiscard]] constexpr bool validControlKind(ControlKind kind) noexcept
    {
        return kind <= ControlKind::HatSwitch;
    }

    /// @brief Combines generic control classes from multiple sources.
    [[nodiscard]] constexpr ControlKind mergeControlKinds(ControlKind left, ControlKind right) noexcept
    {
        return left == ControlKind::Unknown ? right : (right == ControlKind::Unknown || left == right ? left : ControlKind::Unknown);
    }

    /// @brief Returns the concise label for one control category.
    [[nodiscard]] constexpr std::string_view controlCategoryName(ControlCategory category) noexcept
    {
        switch(category)
        {
        case ControlCategory::Key:
            return "Key";
        case ControlCategory::Button:
            return "Button";
        case ControlCategory::Axis:
            return "Axis";
        case ControlCategory::Slider:
            return "Slider";
        case ControlCategory::Hat:
            return "Hat";
        case ControlCategory::Dial:
            return "Dial";
        case ControlCategory::Wheel:
            return "Wheel";
        case ControlCategory::Touch:
            return "Touch";
        case ControlCategory::Sensor:
            return "Sensor";
        case ControlCategory::Pointer:
            return "Pointer";
        case ControlCategory::Switch:
            return "Switch";
        case ControlCategory::None:
            break;
        }
        return {};
    }

    /// @brief Confidence level for a device's persistent identity.
    enum class IdentityConfidence : std::uint8_t
    {
        None,           ///< No stable identity is known.
        ModelOnly,      ///< Identity describes a model or product family.
        ConnectionPath, ///< Identity includes a stable connection path.
        DeviceUnique    ///< Identity is unique to the physical device.
    };

    /// @brief Backend that authored or owns an input observation.
    enum class BackendKind : std::uint8_t
    {
        GameInput,             ///< Microsoft GameInput.
        Win32RawInput,         ///< Windows Raw Input.
        Win32WindowMessage,    ///< Windows window-message input.
        Win32Hid,              ///< Windows HID access.
        XInput,                ///< Microsoft XInput.
        Evdev,                 ///< Linux evdev.
        Hidraw,                ///< Linux hidraw.
        Synthetic,             ///< Explicit software producer.
        OpenXr,                ///< OpenXR runtime.
        DirectInput,           ///< Microsoft DirectInput.
        Win32PrecisionTouchpad ///< Windows Precision Touchpad pointer input.
    };

    /// ------------------------------------------------------------
    /// Backend status
    /// ------------------------------------------------------------

    /// @brief Availability state of one platform input backend in the current session.
    enum class BackendStatus : std::uint8_t
    {
        Enabled,     ///< Initialized and enabled for capture.
        Disabled,    ///< Excluded by configuration; not initialized or polled.
        Unavailable, ///< Selected, but its runtime or dependency is unavailable.
        NotAttached, ///< Selected, but requires a window attachment that is not active.
        Unsupported, ///< Not implemented or not supported on this platform.
        Failed       ///< Selected, but initialization failed.
    };

    /// @brief Availability status and optional initialization detail for one backend.
    struct BackendInfo
    {
        BackendKind backend = BackendKind::Synthetic;      ///< Backend category.
        BackendStatus status = BackendStatus::Unsupported; ///< Current session availability.
        std::string detail{};                              ///< Concise reason when unavailable or failed.
    };

    /// ------------------------------------------------------------
    /// Event causes and value provenance
    /// ------------------------------------------------------------

    /// @brief Cause attached to a published event.
    enum class EventCause : std::uint8_t
    {
        Reported,      ///< Directly reported by an authoritative source.
        Synthesized,   ///< Produced by an explicit software source.
        FocusLost,     ///< Invalidated because input focus was lost.
        Disconnected,  ///< Invalidated because the source disconnected.
        SourceChanged, ///< Changed because an authoritative source changed.
        Resynchronized ///< Published while recovering from a discontinuity.
    };

    /// @brief Native numeric storage metadata.
    enum class NumericStorage : std::uint8_t
    {
        Unknown,    ///< Native storage is unknown.
        Signed8,    ///< Signed 8-bit integer.
        Signed16,   ///< Signed 16-bit integer.
        Signed32,   ///< Signed 32-bit integer.
        Signed64,   ///< Signed 64-bit integer.
        Unsigned8,  ///< Unsigned 8-bit integer.
        Unsigned16, ///< Unsigned 16-bit integer.
        Unsigned32, ///< Unsigned 32-bit integer.
        Unsigned64, ///< Unsigned 64-bit integer.
        Float32,    ///< 32-bit floating-point value.
        Float64     ///< 64-bit floating-point value.
    };

    /// @brief Optional linear presentation transform for an absolute numeric control.
    /// @details Absolute, unitless controls with supported range metadata use the selected logical-frame scale. Relative values and physical
    /// measurements remain in their reported scale.
    enum class NormalizationMode : std::uint8_t
    {
        None,     ///< No normalized representation is declared.
        Unipolar, ///< Map the declared minimum and maximum to [0, 1].
        Bipolar   ///< Map the declared minimum, neutral, and maximum to [-1, 0, 1].
    };

    /// @brief Provenance category for an authored value.
    enum class ValueProvenance : std::uint8_t
    {
        NativeDecoded,      ///< Decoded directly from native source data.
        NativeApiProcessed, ///< Produced by a native API after its own processing.
        Synthetic,          ///< Produced by an explicit software source.
        DecoderAuthored     ///< Produced and published by a registered device decoder.
    };

    /// ------------------------------------------------------------
    /// Control identities and selectors
    /// ------------------------------------------------------------

    /// @brief Vocabulary domain for a recognized control identity.
    /// @note This is a naming domain, not a device class or backend selection. Generic identities are numbered per logical device.
    enum class StandardDomain : std::uint8_t
    {
        None,     ///< No standard domain.
        Keyboard, ///< Keyboard or keypad control.
        Mouse,    ///< Pointing-device control.
        Gamepad,  ///< Conventional gamepad control.
        Pointer,  ///< Window-level pointer control.
        Sensor,   ///< Generic physical or spatial sensor.
        Generic   ///< Category and ordinal for a device-local, otherwise-unstandardized control.
    };

    /// @brief Strongly typed identity for a standard or device-local generic input control.
    struct StandardId
    {
        StandardDomain domain = StandardDomain::None; ///< Vocabulary domain.
        std::uint32_t code = 0;                       ///< Domain-specific code; use Standard::Generic helpers for numbered identities.

        /// @brief Reports whether this standard identifier is complete and well formed.
        /// @return `true` for a nonzero code in a named domain or a valid device-local generic category and ordinal.
        [[nodiscard]] constexpr bool isValid() const noexcept
        {
            switch(domain)
            {
            case StandardDomain::Keyboard:
            case StandardDomain::Mouse:
            case StandardDomain::Gamepad:
            case StandardDomain::Pointer:
            case StandardDomain::Sensor:
                return code != 0;
            case StandardDomain::Generic:
            {
                const std::uint32_t category = code >> 21U;
                const std::uint32_t index = code & 0x001F'FFFFU;
                return category != 0 && (category & (category - 1U)) == 0 && validControlCategories(static_cast<ControlCategory>(category)) &&
                       index != 0;
            }
            case StandardDomain::None:
                return false;
            }
            return false;
        }

        friend constexpr bool operator==(StandardId, StandardId) noexcept = default;
    };

    /// @brief Reports whether an identity uses the device-local generic vocabulary.
    [[nodiscard]] constexpr bool isGenericStandardId(StandardId standard) noexcept
    {
        return standard.domain == StandardDomain::Generic && standard.isValid();
    }

    /// @brief Canonical HID identity for one physical control or component.
    /// @details Usage identity remains meaningful across native backends when the same HID descriptor is exposed.
    struct HidControlId
    {
        std::uint32_t usagePage = 0;  ///< HID usage page.
        std::uint32_t usage = 0;      ///< HID usage within usagePage.
        std::uint32_t collection = 0; ///< HID link collection.
        std::uint32_t reportId = 0;   ///< HID input report identifier.
        std::uint32_t component = 0;  ///< Zero-based component within a repeated usage.

        /// @brief Reports whether the usage identity is complete.
        /// @return `true` when both the usage page and usage are nonzero.
        [[nodiscard]] constexpr bool isValid() const noexcept
        {
            return usagePage != 0 && usage != 0;
        }

        friend constexpr bool operator==(HidControlId, HidControlId) noexcept = default;
    };

    /// @brief One HID field value decoded from a backend report.
    struct HidFieldValue
    {
        HidControlId identity{}; ///< HID usage and component identity.
        Value value{};           ///< Current value decoded by the backend.
    };

    /// @brief Canonical identity exposed for one input control.
    /// @details A valid StandardId is the primary identity. Generic IDs are device-local and retain HID detail when available.
    struct ControlIdentity
    {
        std::optional<StandardId> standard{}; ///< Optional semantic or device-local generic standard identity.
        std::optional<HidControlId> hid{};    ///< Optional canonical HID identity.

        /// @brief Reports whether at least one canonical identity is present.
        /// @return `true` when a valid standard or HID identity is available.
        [[nodiscard]] constexpr bool isValid() const noexcept
        {
            return (standard.has_value() && standard->isValid()) || (hid.has_value() && hid->isValid());
        }

        friend constexpr bool operator==(ControlIdentity, ControlIdentity) noexcept = default;
    };

    /// @brief Persistent selector for an input element.
    /// @details Criteria may include a persistent key, standard or HID identity, value kind, and reporting mode. Pair Generic StandardIds with the
    ///          device identity. Runtime IDs are not part of this type.
    struct ElementSelector
    {
        std::optional<std::string_view> persistentKey{}; ///< Optional producer-defined persistent binding key.
        std::optional<StandardId> standard{};            ///< Optional semantic or device-local generic control identity.
        std::optional<HidControlId> hid{};               ///< Optional canonical HID control identity.
        std::optional<ValueKind> kind{};                 ///< Optional typed-value requirement.
        std::optional<ReportingMode> reporting{};        ///< Optional reporting-mode requirement.
        std::optional<ControlKind> controlKind{};        ///< Optional generic control-class requirement.

        /// @brief Reports whether at least one selection criterion is present.
        /// @return `true` when the selector contains a criterion.
        [[nodiscard]] constexpr bool isValid() const noexcept
        {
            const bool hasCriterion = persistentKey.has_value() || standard.has_value() || hid.has_value() || kind.has_value() ||
                                      reporting.has_value() || controlKind.has_value();
            const bool persistentKeyValid = !persistentKey.has_value() || !persistentKey->empty();
            const bool standardValid = !standard.has_value() || standard->isValid();
            const bool hidValid = !hid.has_value() || hid->isValid();
            const bool controlKindValid = !controlKind.has_value() || validControlKind(*controlKind);
            return hasCriterion && persistentKeyValid && standardValid && hidValid && controlKindValid;
        }
    };

    /// @brief Optional criteria for matching logical device descriptors.
    /// @details Every supplied criterion must match. An empty selector matches every device.
    struct DeviceSelector
    {
        std::optional<std::string_view> persistentKey{};  ///< Optional backend-neutral device key.
        std::optional<DeviceOrigin> origin{};             ///< Optional physical, virtual, or service origin.
        std::optional<std::uint16_t> vendorId{};          ///< Optional vendor identifier.
        std::optional<std::uint16_t> productId{};         ///< Optional product identifier.
        DeviceCategory categories = DeviceCategory::None; ///< Required capabilities; all selected bits must be present.

        /// @brief Reports whether the selector's criteria are valid.
        [[nodiscard]] constexpr bool isValid() const noexcept
        {
            constexpr std::uint8_t knownCategories = (1U << 7U) - 1U;
            const bool keyValid = !persistentKey.has_value() || !persistentKey->empty();
            const auto categoryBits = static_cast<std::uint8_t>(categories);
            const bool originValid = !origin.has_value() || *origin <= DeviceOrigin::OperatingSystemService;
            return keyValid && originValid && (categoryBits & static_cast<std::uint8_t>(~knownCategories)) == 0;
        }
    };

    /// ------------------------------------------------------------
    /// Element and device descriptors
    /// ------------------------------------------------------------

    /// @brief Numeric range, unit, and native-storage metadata.
    struct NumericInfo
    {
        NumericStorage nativeStorage = NumericStorage::Unknown;    ///< Native storage representation.
        NormalizationMode normalization = NormalizationMode::None; ///< Logical-frame transform, when supported.
        std::optional<Scalar> minimum{};                           ///< Optional minimum representable value.
        std::optional<Scalar> maximum{};                           ///< Optional maximum representable value.
        std::optional<Scalar> neutral{};                           ///< Optional neutral or center value.
        Unit unit = Unit::Unspecified;                             ///< Physical or backend-defined unit.
        std::int32_t unitExponent = 0;                             ///< Decimal exponent applied to unit values.
        bool nullStateSupported = false;                           ///< Whether the source has a distinct null state.
    };

    /// @brief Metadata for one numeric component of an element.
    struct ComponentInfo
    {
        std::uint8_t index = 0; ///< Zero-based component index.
        std::string name{};     ///< Human-readable UTF-8 component name.
        NumericInfo numeric{};  ///< Numeric metadata for this component.
    };

    /// @brief Stable descriptor for one input element.
    struct ElementInfo
    {
        // Identity
        ElementId id{};                                     ///< Runtime element identity.
        std::string name{};                                 ///< Human-readable UTF-8 name.
        std::string persistentKey{};                        ///< Producer-owned persistent descriptor key.
        ControlIdentity identity{};                         ///< Semantic or device-local generic standard identity and/or canonical HID identity.
        ControlCategory categories = ControlCategory::None; ///< Descriptive control categories unioned from contributing backends and decoders.
        ControlKind controlKind = ControlKind::Unknown;     ///< Generic control class when the descriptor can classify it reliably.

        // Value description
        ValueKind kind = ValueKind::None;                  ///< Typed value kind.
        ReportingMode reporting = ReportingMode::Absolute; ///< Absolute state or relative numeric delta/Boolean sample.
        std::vector<ComponentInfo> components{};           ///< Component metadata in index order.

        // Source ownership
        BackendKind authoritativeBackend = BackendKind::Synthetic;   ///< Backend that owns the value.
        ValueProvenance provenance = ValueProvenance::NativeDecoded; ///< Value provenance category.
        DecoderId decoder{};                                         ///< Decoder that authored this element, or invalid for native elements.
        BackendKind nameBackend = BackendKind::Synthetic;            ///< Backend whose label won when sources exposed the same control.
    };

    /// @brief One backend source contributing to a logical device.
    /// @details A logical device may contain multiple sources when the backend
    /// exposes one physical device through more than one input interface.
    struct SourceInfo
    {
        // Backend identity
        BackendKind backend = BackendKind::Synthetic; ///< Backend category.
        std::string backendName{};                    ///< Human-readable UTF-8 backend name.
        bool active = false;                          ///< Whether this source is currently active.

        // Persistent identity and transport
        std::string persistentKey{};                                      ///< Source-specific persistent identity when available.
        std::string transportLocator{};                                   ///< Opaque locator accepted by a source transport when available.
        IdentityConfidence identityConfidence = IdentityConfidence::None; ///< Confidence in persistentKey.

        // Vendor identity
        std::optional<std::uint16_t> vendorId{};  ///< Optional source vendor identifier.
        std::optional<std::uint16_t> productId{}; ///< Optional source product identifier.

        // Known capabilities
        DeviceCategory categories = DeviceCategory::None; ///< Capabilities identified by this backend source.
        std::string deviceName{};                         ///< Human-readable device name reported by this backend, when available.
    };

    /// @brief Stable descriptor for one logical runtime device.
    /// @details Controls from the same confidently identified physical device
    /// are grouped here, while each contributing backend remains visible in
    /// sources. Ambiguous sources remain separate rather than being guessed.
    struct DeviceInfo
    {
        // Device identity
        DeviceId id{};                                                    ///< Runtime device identity.
        DeviceOrigin origin = DeviceOrigin::Physical;                     ///< Physical, virtual, or service origin.
        std::string name{};                                               ///< Backend-reported UTF-8 device name; empty when unknown.
        std::string manufacturer{};                                       ///< Human-readable UTF-8 manufacturer name.
        std::string persistentKey{};                                      ///< Backend-neutral persistent identity.
        IdentityConfidence identityConfidence = IdentityConfidence::None; ///< Confidence in persistentKey.
        std::optional<std::uint16_t> vendorId{};                          ///< Optional vendor identifier.
        std::optional<std::uint16_t> productId{};                         ///< Optional product identifier.

        // Presentation and capabilities
        std::string displayName{};                        ///< Optional decoder-provided label; empty uses name.
        DeviceCategory categories = DeviceCategory::None; ///< Union of known source and decoder capabilities.

        // Connection state
        bool connected = false;               ///< Whether the descriptor represents a connected source.
        std::uint64_t descriptorRevision = 0; ///< Revision at which this descriptor was published.

        // Contributing sources and controls
        std::vector<SourceInfo> sources{};   ///< Backend sources contributing to the device.
        std::vector<ElementInfo> elements{}; ///< Elements exposed by the device.
    };

    /// @brief Compact device metadata captured with a frame.
    /// @details Full names, sources, and descriptors remain available through System::devices().
    struct DeviceState
    {
        DeviceId id{};                                    ///< Logical device identity.
        DeviceCategory categories = DeviceCategory::None; ///< Known device capabilities.
        bool connected = false;                           ///< Whether at least one source is connected.
    };

    /// ------------------------------------------------------------
    /// Capture and event data
    /// ------------------------------------------------------------

    /// @brief Monotonic clock used for portable input timestamps.
    using Clock = std::chrono::steady_clock;

    /// @brief Observation timestamp with optional native clock correlation.
    struct Timestamp
    {
        // Portable timestamp
        Clock::time_point receivedAt{}; ///< Portable receipt time; zero means unspecified.

        // Optional native clock correlation
        std::uint64_t nativeTicks = 0;       ///< Optional backend-native tick value.
        std::uint64_t nativeFrequency = 0;   ///< Optional native ticks per second.
        std::uint64_t nativeClockDomain = 0; ///< Optional native clock-domain identity.
    };

    /// @brief Latest exact source value and interval transition counters for one element.
    struct ElementState
    {
        // Current state
        ElementId id{};                                    ///< Runtime element identity.
        ReportingMode reporting = ReportingMode::Absolute; ///< Whether values replace state or report relative input.
        Value value{};                                     ///< Latest source-scale value.
        ValueValidity validity = ValueValidity::Unknown;   ///< Quality of value.
        Timestamp lastObservation{};                       ///< Timestamp of the latest source observation.

        // Interval transitions
        std::uint32_t becameTrueCount = 0;  ///< Boolean false-to-true transitions in the last frame interval.
        std::uint32_t becameFalseCount = 0; ///< Boolean true-to-false transitions in the last frame interval.
        std::uint32_t repeatCount = 0;      ///< Repeated reports in the last frame interval.
        SurfaceId surface{};                ///< Surface of the latest observation, or invalid for device-wide input.
    };

    /// @brief Kind of event published in a frame.
    enum class EventKind : std::uint8_t
    {
        ElementChanged,      ///< Element value changed.
        ElementRepeated,     ///< Element repeated its current value.
        ElementInvalidated,  ///< Element value became unavailable or stale.
        ControlChanged,      ///< Aggregate standard control state changed on a logical device.
        ControlValueChanged, ///< Aggregate identified numeric control changed on a logical device.
        ControlInvalidated,  ///< An identified control has no remaining valid source.
        DeviceConnected,     ///< Device became available.
        DeviceDisconnected,  ///< Device became unavailable.
        DeviceChanged,       ///< Device descriptor changed.
        TextCommitted,       ///< Text was committed to a surface.
        CompositionStarted,  ///< Text composition began.
        CompositionUpdated,  ///< Text composition changed.
        CompositionFinished  ///< Text composition ended.
    };

    /// @brief Element value transition payload.
    struct ElementEvent
    {
        ElementId id{};             ///< Element whose value changed.
        Value value{};              ///< Logical-frame value; source values are available through Frame::sourceEvents().
        Value previousValue{};      ///< Previous value when previousKnown is true.
        bool previousKnown = false; ///< Whether previousValue was a valid prior observation.
    };

    /// @brief Aggregate state transition or invalidation for one identified Boolean control.
    /// @details Compatible sources with the same device and identity combine as active when any source is active. A valid StandardId is primary;
    ///          HID identity is the fallback. Generic StandardIds are device-local and retain HID detail when available.
    ///          `ControlInvalidated` uses this payload when the final valid source disappears, even if the control was already inactive.
    struct ControlEvent
    {
        DeviceId device{};           ///< Logical device whose aggregate control state changed.
        ControlIdentity identity{};  ///< StandardId and/or HID identity; generic IDs retain HID detail when available.
        bool previousActive = false; ///< Aggregate state before the transition.
        bool active = false;         ///< Aggregate state after the transition.
        bool previousKnown = false;  ///< Whether the aggregate state before the transition had a valid source.
    };

    /// @brief Logical value transition for one identified non-Boolean control on a logical device.
    struct ControlValueEvent
    {
        DeviceId device{};                                 ///< Logical device owning the control.
        ControlIdentity identity{};                        ///< StandardId and/or HID identity; generic IDs retain HID detail when available.
        ValueKind kind = ValueKind::None;                  ///< Kind of value, matching the Value alternative.
        ReportingMode reporting = ReportingMode::Absolute; ///< Absolute state or frame-relative delta.
        Value value{};                                     ///< Logical current value or accumulated relative delta.
        Value previousValue{};                             ///< Previous logical value when previousKnown is true.
        bool previousKnown = false;                        ///< Whether a prior absolute value is known.
        ValueValidity validity = ValueValidity::Valid;     ///< Current logical value quality.
    };

    /// @brief Current aggregate state and interval edges for one device-control identity pair.
    struct ControlState
    {
        DeviceId device{};                                 ///< Logical device owning the aggregate control.
        ControlIdentity identity{};                        ///< StandardId and/or HID identity; generic IDs retain HID detail when available.
        std::uint32_t pressCount = 0;                      ///< Aggregate false-to-true transitions in the interval.
        std::uint32_t releaseCount = 0;                    ///< Aggregate true-to-false transitions in the interval.
        bool active = false;                               ///< Whether any valid source currently reports the control active.
        ValueKind kind = ValueKind::Boolean;               ///< Value kind of the selected logical value.
        ReportingMode reporting = ReportingMode::Absolute; ///< Value reporting mode.
        Value value{};                                     ///< Selected logical absolute state or accumulated relative delta.
        ValueValidity validity = ValueValidity::Unknown;   ///< Whether a selected value is available.
        SurfaceId surface{};                               ///< Surface of the latest observation, or invalid for device-wide input.
    };

    /// @brief Device descriptor transition payload.
    struct DeviceEvent
    {
        DeviceId id{};                        ///< Device whose descriptor changed.
        std::uint64_t descriptorRevision = 0; ///< Revision associated with the transition.
    };

    /// @brief Text composition or commit payload encoded as UTF-8.
    struct TextEvent
    {
        std::string utf8{};                   ///< UTF-8 text payload.
        std::size_t selectionStartBytes = 0;  ///< Selection start measured in UTF-8 bytes.
        std::size_t selectionLengthBytes = 0; ///< Selection length measured in UTF-8 bytes.
        bool canceled = false;                ///< Whether the composition was canceled.
    };

    /// @brief Payload alternatives carried by an Event.
    using EventPayload = std::variant<ElementEvent, ControlEvent, ControlValueEvent, DeviceEvent, TextEvent>;

    /// @brief One ordered event in a captured frame.
    struct Event
    {
        // Event ordering and timing
        std::uint64_t sequence = 0; ///< Monotonic event sequence within the open session.
        Timestamp timestamp{};      ///< Event observation time.

        // Event category and payload
        EventKind kind = EventKind::ElementChanged; ///< Event category.
        EventCause cause = EventCause::Reported;    ///< Why the event was published.
        EventPayload data{};                        ///< Category-specific payload.
        SurfaceId surface{};                        ///< Window surface, or invalid for device-wide input.
    };

    /// ------------------------------------------------------------
    /// Session health and configuration
    /// ------------------------------------------------------------

    /// @brief Health counters accumulated during the current open session.
    struct Health
    {
        // Cumulative losses and failures
        std::uint64_t totalDroppedEvents = 0;                ///< Input events discarded after the bounded queue filled.
        std::uint64_t totalDroppedObservations = 0;          ///< Reported backend observations discarded before Input events were published.
        std::uint64_t totalInvalidReports = 0;               ///< Reports rejected by a backend or producer.
        std::uint64_t totalInvalidReportDetailsOmitted = 0;  ///< Invalid-report details not retained.
        std::uint64_t totalBackendFailures = 0;              ///< Backend failures observed by the system.
        std::uint64_t totalBackendFailureDetailsOmitted = 0; ///< Backend failure details not retained.
        std::uint64_t totalDecoderFailures = 0;              ///< Decoder startup or runtime failures.

        // Current availability
        std::size_t activeDeviceCount = 0; ///< Currently connected device count.
    };

    /// @brief Open-time behavior and bounded-storage configuration.
    struct Configuration
    {
        // Frame capture
        std::size_t eventCapacity = 4096;  ///< Maximum pending event summaries; numeric source changes coalesce unless full details are requested.
        bool enableText = true;            ///< Whether text events are accepted.
        bool captureSourceDetails = false; ///< Whether frames retain per-source states and observations.
        bool captureDeviceStates = true;   ///< Whether frames retain the compact device inventory.
        bool captureControlStates = false; ///< Whether frames retain current identified-control states.
        std::size_t maximumPendingTextBytes = std::size_t{64} * std::size_t{1024}; ///< Maximum UTF-8 text retained between captures.

        // Raw report capture
        bool captureRawReports = false;            ///< Whether native raw reports are retained in frames.
        std::size_t rawReportCapacity = 256;       ///< Maximum raw reports retained between captures.
        std::size_t maximumRawReportBytes = 4096;  ///< Maximum bytes per retained raw report.
        std::size_t maximumRawReportFields = 8192; ///< Maximum parsed HID fields retained between captures.

        // Native backend selection
        std::optional<std::vector<BackendKind>> enabledBackends{}; ///< Native backends to enable; unset tries every available backend.
    };
} // namespace GameWIP::Input::Types
