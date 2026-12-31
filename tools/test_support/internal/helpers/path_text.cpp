/// @file path_text.cpp
/// @brief UTF-8 path formatting for TestSupport diagnostics.

#include "test_support/internal/path_text.h"

#include "test_support/files.h"
#include "test_support/internal/status.h"

#include <new>
#include <stdexcept>
#include <system_error>

namespace GameWIP::TestSupport::Internal
{
    std::string pathText(const std::filesystem::path &path)
    {
        const std::u8string encoded = path.u8string();
        return std::string{reinterpret_cast<const char *>(encoded.data()), encoded.size()};
    }
} // namespace GameWIP::TestSupport::Internal

namespace GameWIP::TestSupport
{
    Types::TextResult pathText(const std::filesystem::path &path) noexcept
    {
        using GameWIP::Status::Types::Code;

        try
        {
            return Types::TextResult::success(Internal::pathText(path));
        }
        catch(const std::bad_alloc &)
        {
            return Types::TextResult::failure(Internal::failureStatus(Code::OutOfMemory));
        }
        catch(const std::length_error &)
        {
            return Types::TextResult::failure(Internal::failureStatus(Code::SizeLimitExceeded));
        }
        catch(const std::system_error &error)
        {
            return Types::TextResult::failure(Internal::failureStatus(Code::EncodingFailed, Internal::nativeCode(error.code())));
        }
        catch(const std::runtime_error &)
        {
            return Types::TextResult::failure(Internal::failureStatus(Code::EncodingFailed));
        }
    }
} // namespace GameWIP::TestSupport
