/// @file platform_state.h
/// @brief Private native state shared by FileSystem core and its platform backend.

#pragma once

#include "filesystem/filesystem.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace GameWIP::FileSystem::Internal
{
    /// @brief Platform-owned native file handle state used by File, FileReader, and FileWriter.
    struct FileState
    {
        FileState();
        FileState(const FileState &) = delete;
        FileState &operator=(const FileState &) = delete;
        FileState(FileState &&) = delete;
        FileState &operator=(FileState &&) = delete;
        ~FileState() noexcept;

        // Native handle and open policy
        void *nativeHandle = nullptr; ///< Backend-native file handle owned by this state.
        Types::File::Access access =
            Types::File::Access::ReadWrite; ///< Public access selected at open time; meaningful while nativeHandle is active.
        IO::Types::FlushMode flushOnClose =
            IO::Types::FlushMode::None;             ///< Flush strength attempted before explicit close releases a writable handle.
        std::shared_ptr<std::uint32_t> activeLocks; ///< Shared active-lock count retained by the handle and every detached lock owner.

        // Effective access mode
        bool readable = false;
        bool writable = false;
        bool appendMode = false;
    };

    /// @brief Platform-owned native whole-file lock state.
    struct FileLockState
    {
        FileLockState() noexcept = default;
        FileLockState(const FileLockState &) = delete;
        FileLockState &operator=(const FileLockState &) = delete;
        FileLockState(FileLockState &&) = delete;
        FileLockState &operator=(FileLockState &&) = delete;
        ~FileLockState() noexcept;

        // Detached lock ownership
        void *nativeHandle = nullptr;               ///< Duplicated backend handle that lets the lock outlive its originating wrapper.
        std::shared_ptr<std::uint32_t> activeLocks; ///< Counter shared with the originating file state for explicit-close ResourceBusy checks.

        // Lock state
        bool active = false;
        bool exclusive = false;
    };

    /// @brief Owns one backend directory enumeration and the handles that prevent path-component replacement races.
    struct DirectoryCursorState
    {
        DirectoryCursorState() = default;
        DirectoryCursorState(const DirectoryCursorState &) = delete;
        DirectoryCursorState &operator=(const DirectoryCursorState &) = delete;
        DirectoryCursorState(DirectoryCursorState &&) = delete;
        DirectoryCursorState &operator=(DirectoryCursorState &&) = delete;
        ~DirectoryCursorState() noexcept;

        // Current directory and buffered entry
        Types::Path directoryPath;             ///< Path used to enumerate direct children.
        Types::Directory::Entry bufferedEntry; ///< Next visible entry retained for the caller.

        // Handles and policy retained for enumeration
        std::vector<void *> stableHandles; ///< Native handles retaining strict-policy path components during enumeration.
        void *nativeFindHandle = nullptr;  ///< Backend enumeration handle.
        Types::SymlinkPolicy symlinkPolicy = Types::SymlinkPolicy::DoNotFollow; ///< Policy applied while resolving the directory path.

        // Cursor state
        bool bufferedEntryHidden = false; ///< Whether the buffered entry is hidden.
        bool hasBufferedEntry = false;    ///< Whether a next visible entry is buffered.
        bool finished = false;            ///< Whether enumeration reached the end or failed.
    };
} // namespace GameWIP::FileSystem::Internal
