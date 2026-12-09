#include "parallel.hpp"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdlib>
#include <exception>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>
namespace tank {
namespace {
thread_local bool insideWork = false;
class Pool {
    std::mutex dispatchMutex, mutex;
    std::condition_variable ready, done;
    std::vector<std::thread> threads;
    std::function<void(size_t, size_t)> job;
    std::atomic<size_t> next{};
    size_t count{}, grain{}, generation{};
    unsigned outstanding{};
    bool stopping = false;
    std::exception_ptr error;
    void execute() {
        insideWork = true;
        try {
            for (;;) {
                size_t first = next.fetch_add(grain, std::memory_order_relaxed);
                if (first >= count)
                    break;
                job(first, std::min(first + grain, count));
            }
        } catch (...) {
            std::lock_guard lock(mutex);
            if (!error)
                error = std::current_exception();
        }
        insideWork = false;
    }

  public:
    explicit Pool(unsigned n) {
        for (unsigned i = 1; i < n; i++)
            threads.emplace_back([this] {
                size_t observed = 0;
                for (;;) {
                    std::unique_lock lock(mutex);
                    ready.wait(lock, [&] { return stopping || generation != observed; });
                    if (stopping)
                        return;
                    observed = generation;
                    lock.unlock();
                    execute();
                    lock.lock();
                    if (--outstanding == 0)
                        done.notify_one();
                }
            });
    }
    ~Pool() {
        {
            std::lock_guard lock(mutex);
            stopping = true;
        }
        ready.notify_all();
        for (auto &t : threads)
            t.join();
    }
    unsigned size() const { return unsigned(threads.size()) + 1; }
    void run(size_t n, size_t g, const std::function<void(size_t, size_t)> &fn) {
        if (!n)
            return;
        if (insideWork || threads.empty() || n <= g) {
            fn(0, n);
            return;
        }
        std::lock_guard dispatch(dispatchMutex);
        {
            std::lock_guard lock(mutex);
            job = fn;
            count = n;
            grain = std::max(size_t(1), g);
            next = 0;
            error = {};
            outstanding = unsigned(threads.size());
            generation++;
        }
        ready.notify_all();
        execute();
        std::unique_lock lock(mutex);
        done.wait(lock, [&] { return outstanding == 0; });
        job = {};
        if (error)
            std::rethrow_exception(error);
    }
};
unsigned defaultCount() {
    if (auto text = std::getenv("TANK_THREADS")) {
        int n = std::atoi(text);
        if (n >= 1 && n <= 32)
            return unsigned(n);
    }
    return std::clamp(std::thread::hardware_concurrency() / 2, 1u, 4u);
}
std::unique_ptr<Pool> &pool() {
    static std::unique_ptr<Pool> value = std::make_unique<Pool>(defaultCount());
    return value;
}
} // namespace
void setWorkerCount(unsigned n) {
    if (n < 1 || n > 32)
        throw std::invalid_argument("Worker count must be 1 through 32");
    pool() = std::make_unique<Pool>(n);
}
unsigned workerCount() {
    return pool()->size();
}
void parallelFor(size_t count, size_t grain, const std::function<void(size_t, size_t)> &work) {
    pool()->run(count, grain, work);
}
} // namespace tank
