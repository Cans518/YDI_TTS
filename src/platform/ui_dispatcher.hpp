#pragma once

#include <functional>

namespace ydi {

// Enqueue onto the event loop without waiting for the callback to run.
using UiDispatcher = std::function<void(std::function<void()>)>;

}
