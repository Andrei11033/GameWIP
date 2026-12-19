/// @file input_decoder_header.cpp
/// @brief Optional Input decoder header self-containment compile check.

#include "input/decoder.h"

static_assert(!GameWIP::Input::BackendSourceRef{}.isValid());
