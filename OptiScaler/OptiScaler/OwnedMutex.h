#pragma once

#include "SysUtils.h"

#include <atomic>
#include <shared_mutex>

class OwnedMutex
{
  private:
    std::shared_mutex mtx;
    std::atomic<uint32_t> owner { 0 }; // don't use 0
    std::atomic<DWORD> ownerThread { 0 };

  public:
    void lock(uint32_t _owner)
    {
        mtx.lock();
        ownerThread.store(GetCurrentThreadId(), std::memory_order_release);
        owner.store(_owner, std::memory_order_release);
    }

    // Only unlocks if owner and thread match
    void unlockThis(uint32_t _owner)
    {
        if (_owner == 0)
            return;

        const DWORD currentThread = GetCurrentThreadId();
        const DWORD lockThread = ownerThread.load(std::memory_order_acquire);
        uint32_t expected = _owner;

        if (lockThread != currentThread)
        {
            LOG_WARN("Cross-thread unlock ignored: current_owner: {}, _owner: {}, lockThread: {}, currentThread: {}",
                     owner.load(std::memory_order_acquire), _owner, lockThread, currentThread);
            return;
        }

        if (!owner.compare_exchange_strong(expected, 0, std::memory_order_acq_rel, std::memory_order_acquire))
        {
            LOG_WARN("current_owner: {}, _owner: {}", expected, _owner);
            return;
        }

        ownerThread.store(0, std::memory_order_release);
        mtx.unlock();
    }

    uint32_t getOwner() { return owner.load(std::memory_order_seq_cst); }

    // Locking again from the same thread would deadlock, the mutex isn't recursive
    bool isLockedByThisThread() { return ownerThread.load(std::memory_order_acquire) == GetCurrentThreadId(); }
};

class OwnedLockGuard
{
  private:
    OwnedMutex& _mutex;
    uint32_t _owner_id;

  public:
    OwnedLockGuard(OwnedMutex& mutex, uint32_t owner_id) : _mutex(mutex), _owner_id(owner_id)
    {
        _mutex.lock(_owner_id);
    }

    ~OwnedLockGuard() { _mutex.unlockThis(_owner_id); }
};
