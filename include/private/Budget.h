/** @file Nonblocking admission shared by cooperating CPU inference clients. */
#pragma once
#include "Review.h"
#include <stdexcept>
#ifdef __linux__
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace keepitclean
{
/// One lane. The filter mutex serializes calls. Each profile opens its own file description.
class Slot
{
  public:
    /// Release kernel ownership even on worker startup failure.
    ~Slot()
    {
#ifdef __linux__
        if (m_fd >= 0)
            ::close(m_fd);
#endif
    }

    /** @brief Open an optional file on a trusted local filesystem before processing messages.
     * @param name Unique per lane across cooperating processes. Throws if unavailable.
     */
    void openShared(const std::string& name)
    {
#ifdef __linux__
        m_fd = ::open(name.c_str(), O_CLOEXEC | O_CREAT | O_RDWR | O_NOFOLLOW, 0600);
        if (m_fd < 0)
            throw std::runtime_error("budget file");
#else
        (void)name;
        throw std::invalid_argument("shared budget requires Linux");
#endif
    }

    /** @brief Reserve the slot without waiting. Kernel locks disappear on process death.
     * @return True if the caller owns this lane until finish().
     */
    bool take()
    {
        if (m_active)
            return false;
        auto now = _now();
#ifdef __linux__
        if (m_fd >= 0)
        {
            if (flock(m_fd, LOCK_EX | LOCK_NB) != 0)
                return false;
            int64_t ready{};
            auto n = pread(m_fd, &ready, sizeof(ready), 0);
            if (n != 0 && n != sizeof(ready))
            {
                flock(m_fd, LOCK_UN);
                return false;
            }
            // A stale monotonic timestamp after reboot cannot reserve hours of work.
            m_ready = (ready > now + 6000000) ? 0 : ready;
        }
#endif
        if (now < m_ready)
        {
#ifdef __linux__
            if (m_fd >= 0)
                flock(m_fd, LOCK_UN);
#endif
            return false;
        }
        m_started = now;
        m_active = true;
        return true;
    }

    /** @brief Return a reservation and publish its cooldown before unlocking.
     * @param percent Active fraction in percent. Use 100 for cancelled reservations.
     */
    void finish(uint32_t percent)
    {
        auto now = _now();
        m_ready = now + std::min<int64_t>(60000, now - m_started) * (100 - percent) / percent;
#ifdef __linux__
        if (m_fd >= 0)
        {
            if (pwrite(m_fd, &m_ready, sizeof(m_ready), 0) != sizeof(m_ready))
                return; // Disable this lane on storage failure.
            flock(m_fd, LOCK_UN);
        }
#endif
        m_active = false;
    }

  private:
    /// @return Monotonic milliseconds shared by processes on this host.
    static int64_t _now()
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
    }

    int m_fd{-1};        ///< Optional Linux lock descriptor.
    bool m_active{};     ///< Prevent reacquisition via the same open descriptor.
    int64_t m_started{}; ///< Reservation time in monotonic milliseconds.
    int64_t m_ready{};   ///< Next admission time in the same clock domain.
};
} // namespace keepitclean
