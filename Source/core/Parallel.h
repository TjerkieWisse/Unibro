#pragma once

#include <functional>

#ifndef UNI_NO_THREADS
 #include <atomic>
 #include <mutex>
 #include <thread>
 #include <vector>
#endif

namespace uni
{
#ifdef UNI_NO_THREADS
struct Turn { explicit Turn (int&) {} };
using Turns = int;
#else
using Turns = std::mutex;
using Turn = std::lock_guard<std::mutex>; // one at a time
#endif

// Does work (0) to work (n - 1), several at a time where that's possible. Leaves a core for the DAW.
inline void forEach (int n, const std::function<void (int)>& work)
{
   #ifdef UNI_NO_THREADS
    for (int i = 0; i < n; ++i) work (i);
   #else
    const int cores = (int) std::thread::hardware_concurrency();
    const int helpers = std::max (0, std::min ({ n, cores - 1, 8 }) - 1);
    std::atomic<int> next { 0 };
    const auto run = [&] { for (int i = next++; i < n; i = next++) work (i); };
    std::vector<std::thread> threads;
    for (int i = 0; i < helpers; ++i) threads.emplace_back (run);
    run();
    for (auto& t : threads) t.join();
   #endif
}
} // namespace uni
