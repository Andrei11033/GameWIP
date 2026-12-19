/// @file filesystem.cpp
/// @brief Win32 FileSystem validation fixtures.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "base/thread_name.h"

#include "validation/tests/filesystem/platform.h"

#include "filesystem/filesystem.h"
#include "filesystem/platform/win32/internal/test_hooks.h"
#include "test_support/test_support.h"

#include <windows.h>

#include <chrono>
#include <cstdlib>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

namespace
{
    namespace FileSystem = GameWIP::FileSystem;
    namespace TestSupport = GameWIP::TestSupport;

#if FILESYSTEM_INTERNAL_TEST_HOOKS

    /// ------------------------------------------------------------
    /// Move synchronization
    /// ------------------------------------------------------------

    void expectExists(TestSupport::Context &context, std::string_view name, const std::filesystem::path &path, bool expected)
    {
        const auto result = FileSystem::exists(path);

        if(!result.ok())
        {
            const auto *diagnostic = result.status().diagnostic();
            context.fail(
                name,
                std::format(
                    "existence query failed: code={} detail={}",
                    static_cast<int>(result.status().code()),
                    diagnostic == nullptr ? "" : diagnostic->message));
            return;
        }

        static_cast<void>(context.expectEq(name, expected, result.value()));
    }

    void testMoveSynchronization(TestSupport::Context &context, const std::filesystem::path &root)
    {
        // Replace the destination parent while strict move validation is paused.
        const std::filesystem::path directory = root / "win32-move-synchronization";
        const std::filesystem::path raceSource = directory / "move-race-source.txt";
        const std::filesystem::path validatedParent = directory / "validated-parent";
        const std::filesystem::path parkedParent = directory / "validated-parent-parked";
        const std::filesystem::path destination = validatedParent / "destination.txt";

        static_cast<void>(context.expectTrue("create move synchronization directory", FileSystem::createDirectories(directory).ok()));
        static_cast<void>(context.expectTrue("write move race source", FileSystem::writeAllText(raceSource, "anchored").ok()));
        static_cast<void>(context.expectTrue("create validated move parent", FileSystem::createDirectory(validatedParent).ok()));

        FileSystem::Internal::TestHooks::Win32::armMoveDestinationValidatedPause();
        std::optional<GameWIP::Status::Types::Result<void>> moveRaceResult;
        std::thread moveThread(
            [&]
            {
                GameWIP::Base::setCurrentThreadName("Test Worker");
                moveRaceResult.emplace(FileSystem::movePath(raceSource, destination));
            });
        const bool movePaused = FileSystem::Internal::TestHooks::Win32::waitForMovePause(std::chrono::seconds{5});
        static_cast<void>(context.expectTrue("strict move reaches destination validation pause", movePaused));

        if(movePaused)
        {
            std::error_code renameError;
            std::filesystem::rename(validatedParent, parkedParent, renameError);
            static_cast<void>(context.expectFalse("validated parent can be renamed during pause", static_cast<bool>(renameError)));
            static_cast<void>(context.expectTrue("create replacement move parent", FileSystem::createDirectory(validatedParent).ok()));
        }

        FileSystem::Internal::TestHooks::Win32::releaseMovePause();
        moveThread.join();

        static_cast<void>(context.expectTrue("anchored strict move succeeds", moveRaceResult.has_value() && moveRaceResult->ok()));
        expectExists(context, "anchored move lands in retained parent", parkedParent / "destination.txt", true);
        expectExists(context, "anchored move avoids replacement parent", destination, false);
        FileSystem::Internal::TestHooks::Win32::reset();

        // Mutate the source and destination after the native move commits.
        const std::filesystem::path commitSource = directory / "commit-source.txt";
        const std::filesystem::path commitDestination = directory / "commit-destination.txt";
        static_cast<void>(context.expectTrue("write post-commit source", FileSystem::writeAllText(commitSource, "original").ok()));

        FileSystem::Internal::TestHooks::Win32::armMoveCommittedPause();
        std::optional<GameWIP::Status::Types::Result<void>> committedResult;
        std::thread commitThread(
            [&]
            {
                GameWIP::Base::setCurrentThreadName("Test Worker");
                committedResult.emplace(FileSystem::movePath(commitSource, commitDestination));
            });
        const bool commitPaused = FileSystem::Internal::TestHooks::Win32::waitForMovePause(std::chrono::seconds{5});
        static_cast<void>(context.expectTrue("move reaches committed pause", commitPaused));

        if(commitPaused)
        {
            static_cast<void>(context.expectTrue("source can be recreated after commit", FileSystem::writeAllText(commitSource, "replacement").ok()));
            static_cast<void>(context.expectTrue("destination can be removed after commit", FileSystem::removeFile(commitDestination).ok()));
        }

        FileSystem::Internal::TestHooks::Win32::releaseMovePause();
        commitThread.join();

        static_cast<void>(
            context.expectTrue("native commit remains successful after namespace mutation", committedResult.has_value() && committedResult->ok()));
        const auto recreatedSource = FileSystem::readAllText(commitSource);
        static_cast<void>(context.expectTrue("recreated source query succeeds", recreatedSource.ok()));
        if(recreatedSource.ok())
        {
            static_cast<void>(context.expectEq("recreated source remains caller-visible", std::string{"replacement"}, recreatedSource.value()));
        }
        expectExists(context, "concurrently removed destination remains absent", commitDestination, false);
        FileSystem::Internal::TestHooks::Win32::reset();
    }

    /// ------------------------------------------------------------
    /// Failed unlock recovery
    /// ------------------------------------------------------------

    void testFailedUnlockRecovery(TestSupport::Context &context, const std::filesystem::path &root)
    {
        // Hold the same file through two owners so cleanup can be tested under contention.
        const std::filesystem::path directory = root / "atomic-locks";
        const std::filesystem::path failedUnlockFile = directory / "failed-unlock.txt";

        static_cast<void>(context.expectTrue("create failed-unlock directory", FileSystem::createDirectories(directory).ok()));
        static_cast<void>(context.expectTrue("failed-unlock file write succeeds", FileSystem::writeAllText(failedUnlockFile, "lock").ok()));

        FileSystem::File failedUnlockOwner;
        FileSystem::File failedUnlockCompetitor;
        static_cast<void>(context.expectTrue("failed-unlock owner opens", failedUnlockOwner.open(failedUnlockFile).ok()));
        static_cast<void>(context.expectTrue("failed-unlock competitor opens", failedUnlockCompetitor.open(failedUnlockFile).ok()));

        {
            auto failedUnlockLock = failedUnlockOwner.tryLockExclusive();
            static_cast<void>(context.expectTrue("failed-unlock owner acquires lock", failedUnlockLock.ok()));
            if(!failedUnlockLock.ok())
            {
                return;
            }
            FileSystem::FileLock acquiredLock = std::move(failedUnlockLock).value();

            const auto blockedBeforeCleanup = failedUnlockCompetitor.tryLockExclusive();
            static_cast<void>(context.expectEq(
                "failed-unlock competitor initially blocks",
                GameWIP::Status::Types::Code::WouldBlock,
                blockedBeforeCleanup.status().code()));

            FileSystem::Internal::TestHooks::Win32::setFileUnlockFailure(true);
            const FileSystem::FileLock lockDestroyedDuringFailure = std::move(acquiredLock);
            static_cast<void>(context.expectTrue("failed-unlock injected lock remains active", lockDestroyedDuringFailure.active()));
        }

        // Closing the owner must release the native lock after injected cleanup failure.
        FileSystem::Internal::TestHooks::Win32::reset();
        static_cast<void>(context.expectTrue("failed-unlock owner count clears after lock destruction", failedUnlockOwner.close().ok()));

        auto acquiredAfterFailedUnlockCleanup = failedUnlockCompetitor.tryLockExclusive();
        static_cast<void>(context.expectTrue("closing owner releases native lock after failed lock cleanup", acquiredAfterFailedUnlockCleanup.ok()));
        if(acquiredAfterFailedUnlockCleanup.ok())
        {
            static_cast<void>(context.expectTrue(
                "failed-unlock competitor releases recovered lock",
                std::move(acquiredAfterFailedUnlockCleanup).value().unlock().ok()));
        }
        static_cast<void>(context.expectTrue("failed-unlock competitor closes", failedUnlockCompetitor.close().ok()));
    }
#endif
} // namespace

namespace GameWIP::Test::FileSystemPlatform
{
    /// ------------------------------------------------------------
    /// Symlink fixtures
    /// ------------------------------------------------------------

    bool createSymlink(TestSupport::Context &context, const std::filesystem::path &target, const std::filesystem::path &link, bool directory)
    {
        const DWORD flags = (directory ? SYMBOLIC_LINK_FLAG_DIRECTORY : 0U) | SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE;

        if(CreateSymbolicLinkW(link.wstring().c_str(), target.wstring().c_str(), flags) == FALSE)
        {
            const DWORD error = GetLastError();
            const bool unavailable =
                error == ERROR_PRIVILEGE_NOT_HELD || error == ERROR_ACCESS_DENIED || error == ERROR_NOT_SUPPORTED || error == ERROR_INVALID_FUNCTION;
            const std::string message = std::system_category().message(static_cast<int>(error));

            if(std::getenv("GAMEWIP_REQUIRE_SYMLINK_TESTS") != nullptr || !unavailable)
            {
                context.fail(
                    directory ? "intermediate symlink policy checks" : "file symlink policy checks",
                    std::format("symlink creation failed: native={} message={}", error, message));
                return false;
            }

            context.skip(
                directory ? "intermediate symlink policy checks" : "file symlink policy checks",
                std::format("symlink creation unavailable: {}", message));
            return false;
        }

        return true;
    }

    /// ------------------------------------------------------------
    /// FileSystem validation suites
    /// ------------------------------------------------------------

    void registerSuites(TestSupport::Runner &runner, const std::filesystem::path &root)
    {
#if FILESYSTEM_INTERNAL_TEST_HOOKS
        runner.runSuite(
            "FileSystem move synchronization",
            [&root](TestSupport::Context &context)
            {
                testMoveSynchronization(context, root);
            });
        runner.runSuite(
            "FileSystem failed unlock recovery",
            [&root](TestSupport::Context &context)
            {
                testFailedUnlockRecovery(context, root);
            });
#endif
    }
} // namespace GameWIP::Test::FileSystemPlatform
