#pragma once
#include <mutex>

// Expose the standard mutex and its RAII guard to Clang's capability analysis.
#if defined(__clang__)
#define VAL_LOCK_ATTRIBUTE(x) __attribute__((x))
#else
#define VAL_LOCK_ATTRIBUTE(x)
#endif
#define VAL_GUARDED_BY(m) VAL_LOCK_ATTRIBUTE(guarded_by(m))

class VAL_LOCK_ATTRIBUTE(capability("mutex")) CheckedMutex {
    friend class CheckedLock;
    std::mutex mutex_;
};

class VAL_LOCK_ATTRIBUTE(scoped_lockable) CheckedLock {
public:
    explicit CheckedLock(CheckedMutex& m) VAL_LOCK_ATTRIBUTE(acquire_capability(m)) : guard_(m.mutex_) {}
    ~CheckedLock() VAL_LOCK_ATTRIBUTE(release_capability()) = default;
private:
    std::lock_guard<std::mutex> guard_;
};
