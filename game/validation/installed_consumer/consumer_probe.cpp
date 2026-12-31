/// @file consumer_probe.cpp
/// @brief Shared compile-time API probes for installed GameWIP consumers.

#include "consumer_probe.h"

// Reject test-only definitions on installed targets.
#if defined(ASSERT_INTERNAL_TEST_HOOKS) || defined(FILESYSTEM_INTERNAL_TEST_HOOKS) || defined(TERMINAL_INTERNAL_TEST_HOOKS) || \
    defined(LOGGER_INTERNAL_TEST_HOOKS) || defined(DESKTOP_INTERNAL_TEST_HOOKS)
#error "Installed GameWIP targets must not expose internal test-hook compile definitions."
#endif

// Include only the selected package's public headers.
#if defined(GAMEWIP_CONSUMER_Status)
#include "status/format.h"
#include "status/result.h"
#include "status/status.h"
#elif defined(GAMEWIP_CONSUMER_Unicode)
#include "unicode/unicode.h"
#elif defined(GAMEWIP_CONSUMER_UnicodeStrings)
#include "unicode/strings.h"
#elif defined(GAMEWIP_CONSUMER_Win32Support)
#include "win32_support/handle.h"
#include "win32_support/unicode.h"
#elif defined(GAMEWIP_CONSUMER_HID)
#include "hid/descriptor.h"
#include "hid/usage.h"
#include "hid/version.h"
#elif defined(GAMEWIP_CONSUMER_HIDDevice)
#include "hid/device.h"
#ifdef _WIN32
#include "hid/win32/raw_input_decoder.h"
#endif
#elif defined(GAMEWIP_CONSUMER_IO)
#include "io/io.h"
#include "io/stream.h"
#elif defined(GAMEWIP_CONSUMER_FileSystem)
#include "filesystem/file.h"
#include "filesystem/filesystem.h"
#include "filesystem/path.h"
#elif defined(GAMEWIP_CONSUMER_Terminal)
#include "terminal/input.h"
#include "terminal/output.h"
#include "terminal/output_types.h"
#include "terminal/session.h"
#include "terminal/terminal.h"
#elif defined(GAMEWIP_CONSUMER_Desktop)
#include "desktop/window/cursor.h"
#include "desktop/display/info.h"
#include "desktop/transfer/drag_drop.h"
#include "desktop/window/renderer_bridge.h"
#include "desktop/window.h"
[[nodiscard]] bool probeInstalledAccessibility();
[[nodiscard]] bool probeInstalledDragDrop();
#elif defined(GAMEWIP_CONSUMER_Input)
#include "input/decoder.h"
#include "input/input.h"
#elif defined(GAMEWIP_CONSUMER_InputDesktop)
#include "input/desktop/attachment.h"
#elif defined(GAMEWIP_CONSUMER_Action)
#include "action/action.h"
#elif defined(GAMEWIP_CONSUMER_WindowManager)
#include "window_manager/window_manager.h"
#elif defined(GAMEWIP_CONSUMER_InputDualSense)
#include "input/extensions/dualsense/decoder.h"
#include "input/system.h"
#elif defined(GAMEWIP_CONSUMER_InputDigitizer)
#include "input/extensions/digitizer/decoder.h"
#include "input/system.h"
#elif defined(GAMEWIP_CONSUMER_InputHidControls)
#include "input/extensions/hid_controls/decoder.h"
#include "input/system.h"
#elif defined(GAMEWIP_CONSUMER_Logger)
#include "logger/logger.h"
#elif defined(GAMEWIP_CONSUMER_Assert)
#include "debug/assert/assert.h"
#elif defined(GAMEWIP_CONSUMER_TestSupport)
#include "test_support/test_support.h"
#elif defined(GAMEWIP_CONSUMER_COMBINED) || defined(__INTELLISENSE__)
#if defined(GAMEWIP_INPUT_EXTENSIONS_ENABLED)
#include "input/extensions/dualsense/decoder.h"
#include "input/extensions/digitizer/decoder.h"
#include "input/extensions/hid_controls/decoder.h"
#include "input/system.h"
#endif
#include "hid/device.h"
#include "hid/version.h"
#include "desktop/window/cursor.h"
#include "desktop/display/info.h"
#include "desktop/window/renderer_bridge.h"
#include "desktop/window.h"
#include "action/action.h"
#include "window_manager/window_manager.h"
#else
#error "An isolated consumer package must be selected."
#endif

#include <span>
#include <string>
#include <utility>

namespace GameWIP::Validation
{
    int runInstalledConsumer()
    {
#if defined(GAMEWIP_CONSUMER_Status)
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Result;

        const auto status = GameWIP::Status::Types::Status(Code::Success);
        const auto formatted = GameWIP::Status::formatStatus(status);
        const auto result = Result<int>::success(7);
        return status.ok() && formatted.ok() && formatted.value() == "Success" && result.ok() && result.value() == 7 ? 0 : 1;
#elif defined(GAMEWIP_CONSUMER_Unicode)
        const GameWIP::Unicode::Types::Version version = GameWIP::Unicode::getStandardVersion();
        const GameWIP::Unicode::Types::Utf8::EncodeResult encoded = GameWIP::Unicode::Utf8::encodeScalar(static_cast<char32_t>(0x1F600));
        const bool expectedVersion = version.major == 18 && version.minor == 0 && version.patch == 0;
        const bool encodedNonBmpScalar = encoded.outcome == GameWIP::Unicode::Types::EncodeOutcome::Encoded && encoded.byteCount == 4;
        const bool boundedPrefix = GameWIP::Unicode::Utf8::boundedPrefixBytes("abc", 2) == 2;
        return expectedVersion && encodedNonBmpScalar && boundedPrefix ? 0 : 1;
#elif defined(GAMEWIP_CONSUMER_UnicodeStrings)
        std::u16string utf16;
        std::string utf8;
        const auto toUtf16 = GameWIP::Unicode::Utf8::toUtf16String("installed", utf16);
        const auto toUtf8 = GameWIP::Unicode::Utf16::toUtf8String(utf16, utf8);
        return toUtf16 == GameWIP::Unicode::Types::StringConversionOutcome::Converted &&
                       toUtf8 == GameWIP::Unicode::Types::StringConversionOutcome::Converted && utf8 == "installed"
                   ? 0
                   : 1;
#elif defined(GAMEWIP_CONSUMER_Win32Support)
        std::wstring wide;
        std::string utf8;
        const auto toWide = GameWIP::Win32Support::utf8ToWide("installed", wide);
        const auto toUtf8 = GameWIP::Win32Support::wideToUtf8(wide, utf8);
        const GameWIP::Win32Support::UniqueHandle empty;
        return toWide == GameWIP::Unicode::Types::StringConversionOutcome::Converted &&
                       toUtf8 == GameWIP::Unicode::Types::StringConversionOutcome::Converted && utf8 == "installed" && !empty.isValid()
                   ? 0
                   : 1;
#elif defined(GAMEWIP_CONSUMER_HID)
        const GameWIP::HID::Types::StandardsVersion version = GameWIP::HID::getStandardsVersion();
        const GameWIP::HID::UsageInfo usage = GameWIP::HID::usageInfo({0x01, 0x06});
        const auto flags = GameWIP::HID::decodeFieldFlags(0x102U);
        return version.classDefinition.major == 1 && !usage.pageName.empty() && flags.variable && flags.bufferedBytes &&
                       GameWIP::HID::encodeFieldFlags(flags) == 0x102U
                   ? 0
                   : 1;
#elif defined(GAMEWIP_CONSUMER_HIDDevice)
        GameWIP::HID::DeviceConnection connection;
#ifdef _WIN32
        GameWIP::HID::Win32::RawInputDecoder decoder;
        if(decoder.isOpen() || decoder.maximumDecodedInputValues().status().code() != GameWIP::Status::Types::Code::NotOpen)
        {
            return 1;
        }
#endif
        return connection.isOpen() ? 1 : 0;
#elif defined(GAMEWIP_CONSUMER_IO)
        GameWIP::IO::MemoryWriter writer;
        const auto reserve = writer.reserve(32);
        const auto write = GameWIP::IO::writeAllText(writer, "isolated");
        const auto text = writer.copyText();
        const bool writerAcceptedText = reserve.ok() && write.ok() && text.ok();
        return writerAcceptedText && text.value() == "isolated" ? 0 : 1;
#elif defined(GAMEWIP_CONSUMER_FileSystem)
        const GameWIP::FileSystem::Types::File::ReadOptions options{};
        const bool pathIsValid = GameWIP::FileSystem::pathFromUtf8("isolated.txt").ok();
        return pathIsValid && options.bufferSize > 0 ? 0 : 1;
#elif defined(GAMEWIP_CONSUMER_Terminal)
        static_cast<void>(GameWIP::Terminal::getOutputCapabilities());
        return 0;
#elif defined(GAMEWIP_CONSUMER_Desktop)
        // Exercise independent Desktop APIs and their closed-window results.
        GameWIP::Desktop::Window window;
        const auto capabilities = GameWIP::Desktop::getCapabilities();
        const auto cursor = GameWIP::Desktop::createCursor(std::span<const GameWIP::Desktop::Types::Cursor::ImageView>{});
        const auto feedback = GameWIP::Desktop::Renderer::attachOcclusionProvider(window);
        const auto displayColor = GameWIP::Desktop::Display::getColorInfo(window);
        const bool probesPassed = probeInstalledAccessibility() && probeInstalledDragDrop();

        if(!probesPassed || !capabilities.ok() || cursor.status().code() != GameWIP::Status::Types::Code::InvalidArgument || cursor.hasValue() ||
           GameWIP::Desktop::Renderer::hasOcclusionProvider(window) || feedback.status().code() != GameWIP::Status::Types::Code::NotOpen ||
           displayColor.status().code() != GameWIP::Status::Types::Code::NotOpen)
        {
            return 1;
        }

        return 0;
#elif defined(GAMEWIP_CONSUMER_Input)
        GameWIP::Input::System input;
        const auto openStatus = input.open();
        const auto closeStatus = input.close();
        const bool inputClosed = openStatus.ok() && closeStatus.ok() && !input.isOpen();
        const auto component = GameWIP::Input::Values::component(GameWIP::Input::Types::Value{42.0F}, 0);
        const bool named = GameWIP::Input::Standard::controlName(GameWIP::Input::Standard::Key::A) == "A";
        return inputClosed && named && component == std::optional<GameWIP::Input::Types::Scalar>{GameWIP::Input::Types::Scalar{42.0F}} ? 0 : 1;
#elif defined(GAMEWIP_CONSUMER_InputDesktop)
        GameWIP::Input::Attachment attachment;
        const auto detach = attachment.detach();
        return detach.ok() && !attachment.isAttached() ? 0 : 1;
#elif defined(GAMEWIP_CONSUMER_Action)
        using namespace GameWIP::Action;
        MapDefinition definition{
            .contexts = {{.key = "gameplay", .activeByDefault = true}},
            .actions = {{.key = "player.jump", .kind = Types::ActionKind::Button, .contexts = {"gameplay"}}},
        };
        const auto map = Map::create(std::move(definition));
        if(!map.ok())
        {
            return 1;
        }
        const auto profile = map.value().makeDefaultProfile();
        if(!profile.ok())
        {
            return 1;
        }
        const auto processor = Processor::create(map.value(), std::move(profile).value());
        if(!processor.ok())
        {
            return 1;
        }

        const auto action = map.value().findAction("player.jump");
        return action.has_value() && processor.value().state(*action) != nullptr ? 0 : 1;
#elif defined(GAMEWIP_CONSUMER_WindowManager)
        GameWIP::WindowManager::Manager manager;
        const auto mainWindow = manager.mainWindow();
        const auto update = manager.update(GameWIP::Action::Types::Seconds{});
        const auto closeRequests = manager.takeCloseRequests();
        return mainWindow.ok() && !mainWindow.value().has_value() && update.ok() && !update.value().actionProcessorsUpdated && closeRequests.ok()
                   ? 0
                   : 1;
#elif defined(GAMEWIP_CONSUMER_InputDualSense)
        GameWIP::Input::System input;
        return GameWIP::Input::Extensions::DualSense::addTo(input).ok() ? 0 : 1;
#elif defined(GAMEWIP_CONSUMER_InputDigitizer)
        GameWIP::Input::System input;
        return GameWIP::Input::Extensions::Digitizer::addTo(input).ok() ? 0 : 1;
#elif defined(GAMEWIP_CONSUMER_InputHidControls)
        GameWIP::Input::System input;
        return GameWIP::Input::Extensions::HidControls::addTo(input).ok() ? 0 : 1;
#elif defined(GAMEWIP_CONSUMER_Logger)
        static_cast<void>(GameWIP::Logger::defaultConfig());
        static_cast<void>(GameWIP::Logger::record().field("device", 1));
        return 0;
#elif defined(GAMEWIP_CONSUMER_Assert)
#if !ASSERT_ENABLED && !ASSERT_CHECKS_ENABLED
        // Disabled checks must not evaluate their conditions or messages.
        int conditionEvaluations = 0;
        int messageEvaluations = 0;
        const auto condition = [&]
        {
            ++conditionEvaluations;
            return true;
        };
        [[maybe_unused]] const auto message = [&]
        {
            ++messageEvaluations;
            return "must remain lazy";
        };
        ASSERT(condition());
        ASSERT_MSG(condition(), message());
        ASSERT_INTERACTIVE(condition());
        ASSERT_INTERACTIVE_MSG(condition(), message());
        CHECK(condition());
        CHECK_MSG(condition(), message());
        CHECK_ONCE(condition());
        CHECK_ONCE_MSG(condition(), message());

        if(conditionEvaluations != 0 || messageEvaluations != 0)
        {
            return 1;
        }

        VERIFY(condition());
        VERIFY_MSG(condition(), message());
        VERIFY_INTERACTIVE(condition());
        VERIFY_INTERACTIVE_MSG(condition(), message());
        const bool ensured = ENSURE(condition());
        const bool ensuredWithMessage = ENSURE_MSG(condition(), message());
        const bool rejected = ENSURE_MSG(false, message());
        const bool verificationResultsAreCorrect = conditionEvaluations == 6 && messageEvaluations == 0 && ensured && ensuredWithMessage && !rejected;
        return verificationResultsAreCorrect ? 0 : 1;
#else
        CHECK(true);
        return 0;
#endif
#elif defined(GAMEWIP_CONSUMER_TestSupport)
        // Verify default values and disabled reporting sinks.
        GameWIP::TestSupport::Timer timer;
        const GameWIP::TestSupport::Types::Status status;
        const GameWIP::TestSupport::Types::Process::Result childResult =
            GameWIP::TestSupport::Types::Process::Result::success(GameWIP::TestSupport::Types::Process::Execution{});
        const std::string statusText = GameWIP::TestSupport::formatStatus(status);
        const auto pathText = GameWIP::TestSupport::pathText(std::filesystem::path{"installed"});
        GameWIP::TestSupport::Types::Reporting::Options reportingOptions;
        reportingOptions.writeConsole = false;
        reportingOptions.writeReport = false;

        GameWIP::TestSupport::Runner runner(reportingOptions);
        const auto runnerInitialReport = runner.reportStatus();
        const auto runnerFinalReport = runner.finalize();
        GameWIP::TestSupport::Context context("installed", reportingOptions);
        const auto contextFinalReport = context.finalize();

        const bool processDefaultsAreUsable = status.ok() && statusText == "Success" && pathText.ok() && pathText.value() == "installed" &&
                                              childResult.ok() &&
                                              childResult.value().outcome == GameWIP::TestSupport::Types::Process::Outcome::NotStarted &&
                                              childResult.value().outputBytes.empty();
        const bool runnerReportingIsDisabled = runnerInitialReport.state == GameWIP::TestSupport::Types::Reporting::SinkState::Disabled &&
                                               runnerFinalReport.state == GameWIP::TestSupport::Types::Reporting::SinkState::Disabled &&
                                               contextFinalReport.state == GameWIP::TestSupport::Types::Reporting::SinkState::Disabled;
        const bool defaultsAreUsable = processDefaultsAreUsable && runnerReportingIsDisabled;
        return timer.elapsedMilliseconds() >= 0.0 && defaultsAreUsable ? 0 : 1;
#elif defined(GAMEWIP_CONSUMER_COMBINED) || defined(__INTELLISENSE__)
        GameWIP::Desktop::Window window;
        GameWIP::HID::DeviceConnection connection;
#if defined(GAMEWIP_INPUT_EXTENSIONS_ENABLED)
        GameWIP::Input::System input;
        const auto decoder = GameWIP::Input::Extensions::DualSense::addTo(input);
        const auto digitizer = GameWIP::Input::Extensions::Digitizer::addTo(input);
        const auto hidControls = GameWIP::Input::Extensions::HidControls::addTo(input);
#endif
        const auto feedback = GameWIP::Desktop::Renderer::attachOcclusionProvider(window);
        return GameWIP::HID::getStandardsVersion().classDefinition.major == 1 && !connection.isOpen() &&
#if defined(GAMEWIP_INPUT_EXTENSIONS_ENABLED)
                       decoder.ok() && digitizer.ok() && hidControls.ok() &&
#endif
                       feedback.status().code() == GameWIP::Status::Types::Code::NotOpen &&
                       GameWIP::Desktop::Display::getColorInfo(window).status().code() == GameWIP::Status::Types::Code::NotOpen
                   ? 0
                   : 1;
#endif
    }
} // namespace GameWIP::Validation
