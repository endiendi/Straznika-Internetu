#ifndef RECOVERY_TIMING_H
#define RECOVERY_TIMING_H

#include <stdint.h>

class StartupWifiRecovery
{
public:
    void start(uint32_t now)
    {
        startedAt = now;
        pending = true;
    }

    bool waiting(uint32_t now) const
    {
        return pending && static_cast<uint32_t>(now - startedAt) < 120000UL;
    }

    bool connected()
    {
        bool wasPending = pending;
        pending = false;
        return wasPending;
    }

    void cancel()
    {
        pending = false;
    }

private:
    uint32_t startedAt = 0;
    bool pending = false;
};

inline bool routerOffTimeElapsed(uint32_t now, uint32_t startedAt, uint32_t duration)
{
    return static_cast<uint32_t>(now - startedAt) >= duration;
}

inline bool wifiReconnectDue(bool physicallyConnected, uint32_t now, uint32_t lastAttempt, uint32_t interval)
{
    return !physicallyConnected && static_cast<uint32_t>(now - lastAttempt) >= interval;
}

inline bool failureRequiresReset(bool connected, bool wifiMissing, uint32_t now,
                                 uint32_t missingSince, uint32_t wifiTimeout,
                                 int failures, int failureLimit)
{
    return connected ? failures >= failureLimit
                     : wifiMissing && static_cast<uint32_t>(now - missingSince) >= wifiTimeout;
}

inline uint32_t resetCooldownRemaining(uint32_t now, uint32_t restoredAt, uint32_t delay, int resetCount)
{
    if (resetCount <= 0)
        return 0;
    uint32_t elapsed = static_cast<uint32_t>(now - restoredAt);
    return elapsed >= delay ? 0 : delay - elapsed;
}

inline bool apActivationDue(bool disconnected, uint32_t now, uint32_t disconnectedSince,
                            uint32_t delay)
{
    return disconnected && disconnectedSince != 0 &&
           static_cast<uint32_t>(now - disconnectedSince) >= delay;
}

#endif
