/// @file window_manager_api.cpp
/// @brief Verifies installed WindowManager headers and public type contracts.

#include "window_manager/window_manager.h"

#include <type_traits>

static_assert(!std::is_copy_constructible_v<GameWIP::WindowManager::Manager>);
static_assert(!std::is_move_constructible_v<GameWIP::WindowManager::Manager>);
static_assert(std::is_enum_v<GameWIP::WindowManager::Types::WindowRole>);
static_assert(std::is_enum_v<GameWIP::WindowManager::Types::InputAttachmentPolicy>);
static_assert(std::is_enum_v<GameWIP::WindowManager::Types::ActionWorkerMode>);
static_assert(std::is_enum_v<GameWIP::WindowManager::Types::ClosePolicy>);
static_assert(std::is_aggregate_v<GameWIP::WindowManager::Types::Settings>);
static_assert(std::is_aggregate_v<GameWIP::WindowManager::Types::ActionSettings>);
static_assert(std::is_aggregate_v<GameWIP::WindowManager::Types::OpenResult>);
static_assert(std::is_aggregate_v<GameWIP::WindowManager::Types::WindowInfo>);
static_assert(std::is_aggregate_v<GameWIP::WindowManager::Types::CloseRequest>);
static_assert(std::is_aggregate_v<GameWIP::WindowManager::Types::InputContext>);
static_assert(std::is_aggregate_v<GameWIP::WindowManager::Types::ActionContext>);
