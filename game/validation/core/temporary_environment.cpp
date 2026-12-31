/// @file temporary_environment.cpp
/// @brief Scoped temporary-directory policy shared by validation runners.

#include "validation/temporary_environment.h"

#include <iostream>
#include <string>
#include <system_error>

namespace GameWIP::Validation
{
    ScopedTemporaryEnvironment::ScopedTemporaryEnvironment(const std::filesystem::path &root, std::string_view diagnosticName)
    {
        // Prepare the directory before changing process state.
        std::error_code error;
        std::filesystem::create_directories(root, error);
        if(error)
        {
            std::cerr << diagnosticName << " temporary directory setup failed: " << error.message() << '\n';
            return;
        }

        const std::u8string rootUtf8 = root.u8string();
        const std::string rootText(rootUtf8.begin(), rootUtf8.end());
        processState_.emplace();
        if(!processState_->status().ok())
        {
            std::cerr << diagnosticName << " process-state setup failed.\n";
            return;
        }

        // Keep all overrides alive until the runner returns.
        temporaryDirectory_.emplace(*processState_, "TEMP", rootText);
        temporaryDirectoryAlias_.emplace(*processState_, "TMP", rootText);
        posixTemporaryDirectory_.emplace(*processState_, "TMPDIR", rootText);
        if(!temporaryDirectory_->status().ok() || !temporaryDirectoryAlias_->status().ok() || !posixTemporaryDirectory_->status().ok())
        {
            std::cerr << diagnosticName << " temporary environment setup failed.\n";
            return;
        }
        ready_ = true;
    }

    bool ScopedTemporaryEnvironment::ready() const noexcept
    {
        return ready_;
    }
} // namespace GameWIP::Validation
