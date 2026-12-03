/// @file input_extensions.cpp
/// @brief Registers built Input extensions and reports their outcomes.

#include "runtime/extensions/input_extensions.h"

#include "runtime/input_extension_catalog.h"

#include "runtime/diagnostics/runtime_diagnostics.h"
#include "runtime/logging.h"

#include "logger/logging.h"

#include <format>

namespace
{
    namespace Logger = GameWIP::Logger;
    namespace Diagnostics = GameWIP::Game::RuntimeDiagnostics;
    using LogArea = GameWIP::Game::Logging::Area;
} // namespace

namespace GameWIP::Game::Runtime
{
    /// ------------------------------------------------------------
    /// Input extension registration
    /// ------------------------------------------------------------

    void registerInputExtensions(GameWIP::Input::System &input)
    {
        for(const Internal::InputExtensionRegistration &extension : Internal::kInputExtensions)
        {
            const auto result = extension.addTo(input);
            if(!result.ok())
            {
                Diagnostics::reportWarning(LogArea::Input, std::format("Failed to register Input decoder '{}'", extension.name), result.status());
                continue;
            }

            Logger::info(LogArea::Input, Logger::record().field("decoder", extension.name), "Input decoder registered");
        }
    }
} // namespace GameWIP::Game::Runtime
