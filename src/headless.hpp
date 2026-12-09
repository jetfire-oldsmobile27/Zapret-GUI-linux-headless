#pragma once

#include "cli.hpp"

class QCoreApplication;

namespace zapret {

[[nodiscard]] int runHeadless(const CommandLineOptions& options, QCoreApplication& application);

}  // namespace zapret
