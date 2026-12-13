#pragma once

#include <atomic>

// Tiny spin lock for the audio thread (never blocks the OS scheduler); the same idea as juce::SpinLock.
namespace engine
{
    class SpinLock
    {
    public:
        void lock() { while (flag.test_and_set(std::memory_order_acquire)) {} }
        bool tryLock() { return !flag.test_and_set(std::memory_order_acquire); }
        void unlock() { flag.clear(std::memory_order_release); }

        struct Scoped
        {
            explicit Scoped(SpinLock& l) : lock(l) { lock.lock(); }
            ~Scoped() { lock.unlock(); }
            SpinLock& lock;
        };

        struct ScopedTry
        {
            explicit ScopedTry(SpinLock& l) : lock(l), locked(l.tryLock()) {}
            ~ScopedTry() { if (locked) lock.unlock(); }
            bool isLocked() const { return locked; }
            SpinLock& lock;
            bool locked;
        };

    private:
        std::atomic_flag flag = ATOMIC_FLAG_INIT;
    };
}
