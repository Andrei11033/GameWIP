/// @file value.cpp
/// @brief Implements private value helpers for the portable Input system.

#include "input/internal/value.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <type_traits>
#include <variant>

namespace GameWIP::Input::Internal
{
    namespace
    {
        [[nodiscard]] std::optional<long double> numericScalar(const Types::Scalar &value) noexcept
        {
            return std::visit(
                [](const auto current) -> std::optional<long double>
                {
                    const long double converted = static_cast<long double>(current);
                    return std::isfinite(converted) ? std::optional<long double>{converted} : std::nullopt;
                },
                value);
        }

        [[nodiscard]] bool hasPhysicalUnit(Types::Unit unit) noexcept
        {
            switch(unit)
            {
            case Types::Unit::Metre:
            case Types::Unit::Radian:
            case Types::Unit::Degree:
            case Types::Unit::Second:
            case Types::Unit::MetrePerSecond:
            case Types::Unit::MetrePerSecondSquared:
            case Types::Unit::RadianPerSecond:
            case Types::Unit::DegreePerSecond:
            case Types::Unit::Tesla:
            case Types::Unit::Newton:
                return true;
            case Types::Unit::Unspecified:
            case Types::Unit::Count:
            case Types::Unit::Pixel:
            case Types::Unit::NormalizedByBackend:
            case Types::Unit::Percent:
                return false;
            }
            return true;
        }

        [[nodiscard]] bool hasMeaningfulRangeUnit(Types::Unit unit) noexcept
        {
            return hasPhysicalUnit(unit) || unit == Types::Unit::Count || unit == Types::Unit::Pixel || unit == Types::Unit::Percent;
        }

        [[nodiscard]] bool hasNormalizedBackendUnit(Types::Unit unit) noexcept
        {
            return unit == Types::Unit::NormalizedByBackend;
        }

        [[nodiscard]] std::optional<double> normalizedComponent(
            const Types::Value &value,
            const Types::ElementInfo &element,
            std::size_t componentIndex) noexcept
        {
            if(element.reporting != Types::ReportingMode::Absolute)
            {
                return std::nullopt;
            }

            const auto componentInfo = std::find_if(
                element.components.begin(),
                element.components.end(),
                [componentIndex](const Types::ComponentInfo &candidate)
                {
                    return candidate.index == componentIndex;
                });
            if(componentInfo == element.components.end())
            {
                return std::nullopt;
            }

            const Types::NumericInfo &numeric = componentInfo->numeric;
            if(numeric.unit == Types::Unit::NormalizedByBackend)
            {
                const std::optional<Types::Scalar> raw = component(value, componentIndex);
                const std::optional<long double> current = raw.has_value() ? numericScalar(*raw) : std::nullopt;
                if(!current.has_value())
                {
                    return std::nullopt;
                }
                const double result = static_cast<double>(*current);
                return std::isfinite(result) ? std::optional<double>{result} : std::nullopt;
            }

            if(numeric.normalization == Types::NormalizationMode::None || hasPhysicalUnit(numeric.unit) || !numeric.minimum.has_value() ||
               !numeric.maximum.has_value())
            {
                return std::nullopt;
            }

            const std::optional<Types::Scalar> raw = component(value, componentIndex);
            const std::optional<long double> current = raw.has_value() ? numericScalar(*raw) : std::nullopt;
            const std::optional<long double> minimum = numericScalar(*numeric.minimum);
            const std::optional<long double> maximum = numericScalar(*numeric.maximum);
            if(!current.has_value() || !minimum.has_value() || !maximum.has_value() || *maximum <= *minimum)
            {
                return std::nullopt;
            }

            long double normalized = 0.0L;
            if(numeric.normalization == Types::NormalizationMode::Unipolar)
            {
                normalized = (*current - *minimum) / (*maximum - *minimum);
                normalized = std::clamp(normalized, 0.0L, 1.0L);
            }
            else
            {
                if(!numeric.neutral.has_value())
                {
                    return std::nullopt;
                }

                const std::optional<long double> neutral = numericScalar(*numeric.neutral);
                if(!neutral.has_value() || *neutral <= *minimum || *neutral >= *maximum)
                {
                    return std::nullopt;
                }

                normalized = *current < *neutral ? (*current - *neutral) / (*neutral - *minimum) : (*current - *neutral) / (*maximum - *neutral);
                normalized = std::clamp(normalized, -1.0L, 1.0L);
            }

            const double result = static_cast<double>(normalized);
            return std::isfinite(result) ? std::optional<double>{result} : std::nullopt;
        }

        /// ------------------------------------------------------------
        /// Checked accumulation
        /// ------------------------------------------------------------

        template <typename T> [[nodiscard]] bool addIntegral(T &current, T delta) noexcept
        {
            if constexpr(std::is_signed_v<T>)
            {
                if((delta > 0 && current > std::numeric_limits<T>::max() - delta) ||
                   (delta < 0 && current < std::numeric_limits<T>::lowest() - delta))
                {
                    return false;
                }
            }
            else if(current > std::numeric_limits<T>::max() - delta)
            {
                return false;
            }

            current += delta;
            return true;
        }

        template <typename T> [[nodiscard]] bool addFloating(T &current, T delta) noexcept
        {
            const T result = current + delta;

            if(!std::isfinite(result))
            {
                return false;
            }

            current = result;
            return true;
        }

        template <typename T> [[nodiscard]] bool addVector2(Types::Vector2<T> &current, const Types::Vector2<T> &delta) noexcept
        {
            T x = current.x;
            T y = current.y;

            const bool xAdded = [&]
            {
                if constexpr(std::is_floating_point_v<T>)
                {
                    return addFloating(x, delta.x);
                }
                else
                {
                    return addIntegral(x, delta.x);
                }
            }();

            const bool yAdded = [&]
            {
                if constexpr(std::is_floating_point_v<T>)
                {
                    return addFloating(y, delta.y);
                }
                else
                {
                    return addIntegral(y, delta.y);
                }
            }();

            // Commit only after both component updates pass their overflow checks.
            if(!xAdded || !yAdded)
            {
                return false;
            }

            current = {x, y};
            return true;
        }

        template <typename T> [[nodiscard]] bool addVector3(Types::Vector3<T> &current, const Types::Vector3<T> &delta) noexcept
        {
            T x = current.x;
            T y = current.y;
            T z = current.z;

            const bool xAdded = [&]
            {
                if constexpr(std::is_floating_point_v<T>)
                {
                    return addFloating(x, delta.x);
                }
                else
                {
                    return addIntegral(x, delta.x);
                }
            }();

            const bool yAdded = [&]
            {
                if constexpr(std::is_floating_point_v<T>)
                {
                    return addFloating(y, delta.y);
                }
                else
                {
                    return addIntegral(y, delta.y);
                }
            }();

            const bool zAdded = [&]
            {
                if constexpr(std::is_floating_point_v<T>)
                {
                    return addFloating(z, delta.z);
                }
                else
                {
                    return addIntegral(z, delta.z);
                }
            }();

            // Commit only after every component update passes its overflow check.
            if(!xAdded || !yAdded || !zAdded)
            {
                return false;
            }

            current = {x, y, z};
            return true;
        }
    } // namespace

    void declareRangeNormalization(Types::NumericInfo &numeric) noexcept
    {
        if(numeric.normalization != Types::NormalizationMode::None || hasMeaningfulRangeUnit(numeric.unit) ||
           hasNormalizedBackendUnit(numeric.unit) || numeric.nullStateSupported || !numeric.minimum.has_value() || !numeric.maximum.has_value())
        {
            return;
        }

        const std::optional<long double> minimum = numericScalar(*numeric.minimum);
        const std::optional<long double> maximum = numericScalar(*numeric.maximum);
        if(!minimum.has_value() || !maximum.has_value() || *maximum <= *minimum)
        {
            return;
        }

        if(*minimum >= 0.0L)
        {
            numeric.normalization = Types::NormalizationMode::Unipolar;
            return;
        }

        if(*maximum <= 0.0L)
        {
            return;
        }

        if(!numeric.neutral.has_value())
        {
            numeric.neutral = Types::Scalar{std::int64_t{0}};
        }
        const std::optional<long double> neutral = numericScalar(*numeric.neutral);
        if(neutral.has_value() && *neutral > *minimum && *neutral < *maximum)
        {
            numeric.normalization = Types::NormalizationMode::Bipolar;
        }
    }

    /// ------------------------------------------------------------
    /// Value description and components
    /// ------------------------------------------------------------

    Types::ValueKind valueKind(const Types::Value &value) noexcept
    {
        return static_cast<Types::ValueKind>(value.index());
    }

    std::size_t componentCount(Types::ValueKind kind) noexcept
    {
        switch(kind)
        {
        case Types::ValueKind::Vector2I64:
        case Types::ValueKind::Vector2U64:
        case Types::ValueKind::Vector2F32:
        case Types::ValueKind::Vector2F64:
            return 2;
        case Types::ValueKind::Vector3I64:
        case Types::ValueKind::Vector3U64:
        case Types::ValueKind::Vector3F32:
        case Types::ValueKind::Vector3F64:
            return 3;
        case Types::ValueKind::QuaternionF32:
        case Types::ValueKind::QuaternionF64:
            return 4;
        case Types::ValueKind::Spatial:
            return 7;
        case Types::ValueKind::SignedInteger:
        case Types::ValueKind::UnsignedInteger:
        case Types::ValueKind::Float32:
        case Types::ValueKind::Float64:
            return 1;
        case Types::ValueKind::None:
        case Types::ValueKind::Boolean:
            return 0;
        }

        return 0;
    }

    Types::Value zeroValue(Types::ValueKind kind) noexcept
    {
        switch(kind)
        {
        case Types::ValueKind::None:
            return std::monostate{};
        case Types::ValueKind::Boolean:
            return false;
        case Types::ValueKind::SignedInteger:
            return std::int64_t{0};
        case Types::ValueKind::UnsignedInteger:
            return std::uint64_t{0};
        case Types::ValueKind::Float32:
            return 0.0F;
        case Types::ValueKind::Float64:
            return 0.0;
        case Types::ValueKind::Vector2I64:
            return Types::Vector2I64{};
        case Types::ValueKind::Vector2U64:
            return Types::Vector2U64{};
        case Types::ValueKind::Vector2F32:
            return Types::Vector2F32{};
        case Types::ValueKind::Vector2F64:
            return Types::Vector2F64{};
        case Types::ValueKind::Vector3I64:
            return Types::Vector3I64{};
        case Types::ValueKind::Vector3U64:
            return Types::Vector3U64{};
        case Types::ValueKind::Vector3F32:
            return Types::Vector3F32{};
        case Types::ValueKind::Vector3F64:
            return Types::Vector3F64{};
        case Types::ValueKind::QuaternionF32:
            return Types::QuaternionF32{};
        case Types::ValueKind::QuaternionF64:
            return Types::QuaternionF64{};
        case Types::ValueKind::Spatial:
            return Types::Spatial{};
        }

        return std::monostate{};
    }

    bool hasValueKind(const Types::Value &value, Types::ValueKind kind) noexcept
    {
        return valueKind(value) == kind;
    }

    Types::Value logicalValue(const Types::Value &value, const Types::ElementInfo &element) noexcept
    {
        if(element.reporting != Types::ReportingMode::Absolute)
        {
            return value;
        }

        const std::size_t count = componentCount(valueKind(value));
        if(count == 0 || count > 3)
        {
            return value;
        }

        const std::optional<double> x = normalizedComponent(value, element, 0);
        if(!x.has_value())
        {
            return value;
        }

        if(count == 1)
        {
            return *x;
        }

        const std::optional<double> y = normalizedComponent(value, element, 1);
        if(!y.has_value())
        {
            return value;
        }

        if(count == 2)
        {
            return Types::Vector2F64{*x, *y};
        }

        const std::optional<double> z = normalizedComponent(value, element, 2);
        return z.has_value() ? Types::Value{Types::Vector3F64{*x, *y, *z}} : value;
    }

    std::optional<Types::Scalar> component(const Types::Value &value, std::size_t index) noexcept
    {
        return std::visit(
            [index](const auto &current) -> std::optional<Types::Scalar>
            {
                using T = std::remove_cvref_t<decltype(current)>;
                if constexpr(
                    std::is_same_v<T, std::int64_t> || std::is_same_v<T, std::uint64_t> || std::is_same_v<T, float> || std::is_same_v<T, double>)
                {
                    if(index == 0)
                    {
                        return std::optional<Types::Scalar>{Types::Scalar{current}};
                    }

                    return std::nullopt;
                }
                else if constexpr(
                    std::is_same_v<T, Types::Vector2I64> || std::is_same_v<T, Types::Vector2U64> || std::is_same_v<T, Types::Vector2F32> ||
                    std::is_same_v<T, Types::Vector2F64>)
                {
                    if(index == 0)
                    {
                        return Types::Scalar{current.x};
                    }

                    if(index == 1)
                    {
                        return Types::Scalar{current.y};
                    }

                    return std::nullopt;
                }
                else if constexpr(
                    std::is_same_v<T, Types::Vector3I64> || std::is_same_v<T, Types::Vector3U64> || std::is_same_v<T, Types::Vector3F32> ||
                    std::is_same_v<T, Types::Vector3F64>)
                {
                    if(index == 0)
                    {
                        return Types::Scalar{current.x};
                    }

                    if(index == 1)
                    {
                        return Types::Scalar{current.y};
                    }

                    if(index == 2)
                    {
                        return Types::Scalar{current.z};
                    }

                    return std::nullopt;
                }
                else if constexpr(std::is_same_v<T, Types::QuaternionF32> || std::is_same_v<T, Types::QuaternionF64>)
                {
                    if(index == 0)
                    {
                        return Types::Scalar{current.x};
                    }

                    if(index == 1)
                    {
                        return Types::Scalar{current.y};
                    }

                    if(index == 2)
                    {
                        return Types::Scalar{current.z};
                    }

                    if(index == 3)
                    {
                        return Types::Scalar{current.w};
                    }

                    return std::nullopt;
                }
                else if constexpr(std::is_same_v<T, Types::Spatial>)
                {
                    // Spatial values expose position components before orientation components.
                    if(index < 3)
                    {
                        if(!current.positionValid)
                        {
                            return std::nullopt;
                        }

                        if(index == 0)
                        {
                            return Types::Scalar{current.position.x};
                        }

                        if(index == 1)
                        {
                            return Types::Scalar{current.position.y};
                        }
                        return Types::Scalar{current.position.z};
                    }

                    if(index < 7)
                    {
                        if(!current.orientationValid)
                        {
                            return std::nullopt;
                        }

                        const std::size_t orientationIndex = index - 3;
                        if(orientationIndex == 0)
                        {
                            return Types::Scalar{current.orientation.x};
                        }

                        if(orientationIndex == 1)
                        {
                            return Types::Scalar{current.orientation.y};
                        }

                        if(orientationIndex == 2)
                        {
                            return Types::Scalar{current.orientation.z};
                        }

                        return Types::Scalar{current.orientation.w};
                    }

                    return std::nullopt;
                }
                else
                {
                    return std::nullopt;
                }
            },
            value);
    }

    /// ------------------------------------------------------------
    /// Relative accumulation
    /// ------------------------------------------------------------

    bool addRelative(Types::Value &current, const Types::Value &delta) noexcept
    {
        if(valueKind(current) != valueKind(delta))
        {
            return false;
        }

        return std::visit(
            [](auto &left, const auto &right) -> bool
            {
                using Left = std::remove_cvref_t<decltype(left)>;
                using Right = std::remove_cvref_t<decltype(right)>;
                if constexpr(std::is_same_v<Left, Right> && std::is_integral_v<Left> && !std::is_same_v<Left, bool>)
                {
                    return addIntegral(left, right);
                }
                else if constexpr(std::is_same_v<Left, Right> && std::is_floating_point_v<Left>)
                {
                    return addFloating(left, right);
                }
                else if constexpr(
                    std::is_same_v<Left, Right> && (std::is_same_v<Left, Types::Vector3I64> || std::is_same_v<Left, Types::Vector3U64> ||
                                                    std::is_same_v<Left, Types::Vector3F32> || std::is_same_v<Left, Types::Vector3F64>))
                {
                    return addVector3(left, right);
                }
                else if constexpr(
                    std::is_same_v<Left, Right> && (std::is_same_v<Left, Types::Vector2I64> || std::is_same_v<Left, Types::Vector2U64> ||
                                                    std::is_same_v<Left, Types::Vector2F32> || std::is_same_v<Left, Types::Vector2F64>))
                {
                    return addVector2(left, right);
                }
                else
                {
                    return false;
                }
            },
            current,
            delta);
    }
} // namespace GameWIP::Input::Internal
