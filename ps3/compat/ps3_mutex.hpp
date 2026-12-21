#pragma once
/* The PS3 toolchain's libstdc++ is built without gthreads, so <mutex> has no std::mutex.
 * CoopNet only needs lock() and unlock() under std::lock_guard: give it one on lv2 mutexes
 * (through the pthread stand-in). Declared before <mutex>, which then leaves the name alone. */
#include <bits/c++config.h>
#if !defined(_GLIBCXX_HAS_GTHREADS)
#include <pthread.h>
namespace std {
class mutex {
public:
    mutex() noexcept = default;
    mutex(const mutex&) = delete;
    mutex& operator=(const mutex&) = delete;
    ~mutex() { pthread_mutex_destroy(&m); }
    void lock() { pthread_mutex_lock(&m); }
    void unlock() { pthread_mutex_unlock(&m); }
private:
    pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
};
}
#endif
