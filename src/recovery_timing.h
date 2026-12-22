#ifndef RECOVERY_TIMING_H
#define RECOVERY_TIMING_H

#include <stdint.h>

class InternetStability
{
public:
    void reset()
    {
        state = Unknown;
    }

    bool failure(uint32_t now, uint32_t &stableMs)
    {
        if (state == Failed)
            return false;
        stableMs = state == Online ? static_cast<uint32_t>(now - since) : 0;
        state = Failed;
        since = now;
        return true;
    }

    bool success(uint32_t now, uint32_t &durationMs, bool &recovered)
    {
        recovered = state == Failed;
        if (state == Unknown || recovered)
        {
            durationMs = recovered ? static_cast<uint32_t>(now - since) : 0;
            state = Online;
            since = now;
            return recovered;
        }
        durationMs = static_cast<uint32_t>(now - since);
        if (durationMs < 3600000UL)
            return false;
        since = now;
        return true;
    }

private:
    enum State { Unknown, Online, Failed } state = Unknown;
    uint32_t since = 0;
};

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
