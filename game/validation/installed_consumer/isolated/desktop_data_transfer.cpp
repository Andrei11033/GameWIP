/// @file desktop_data_transfer.cpp
/// @brief Isolated installed-consumer check for desktop/transfer/types.h.

#include "desktop/transfer/types.h"

void consumeWindowDataTransfer()
{
    const GameWIP::Desktop::Types::DataTransfer::Format format{};
    static_cast<void>(format);
}
