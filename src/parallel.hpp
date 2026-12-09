#pragma once
#include <cstddef>
#include <functional>
#include <memory>
namespace tank {
// Includes the calling thread. Configure before starting concurrent work.
void setWorkerCount(unsigned count);
unsigned workerCount();
void parallelFor(size_t count, size_t grain, const std::function<void(size_t, size_t)> &work);
} // namespace tank
