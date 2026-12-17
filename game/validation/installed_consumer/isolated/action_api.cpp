/// @file action_api.cpp
/// @brief Verifies installed Action and Input selector headers compile together.

#include "action/action.h"
#include "input/standard.h"

static_assert(sizeof(GameWIP::Action::Types::ActionId) == sizeof(std::uint32_t));
static_assert(GameWIP::Input::Standard::Key::Space.isValid());
