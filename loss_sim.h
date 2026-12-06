// loss_sim.h - fake packet loss for testing (owner: Tahir). Header-only, thread-safe.
// M2 must call sim_drop() once per packet on SEND (skip sendto) and once on RECEIVE (discard).
#pragma once
#include <mutex>
#include <random>

namespace loss_sim_detail {
    inline std::mutex& mtx() { static std::mutex m; return m; }
    inline double& prob() { static double p = 0.0; return p; }
    inline std::mt19937& rng() { static std::mt19937 g(std::random_device{}()); return g; }
}
inline void sim_set_loss(double p) {                 // called by main from --loss (0.0 .. 1.0)
    std::lock_guard<std::mutex> l(loss_sim_detail::mtx());
    loss_sim_detail::prob() = p < 0 ? 0 : (p > 1 ? 1 : p);
}
inline bool sim_drop() {                             // true => pretend this packet was lost
    std::lock_guard<std::mutex> l(loss_sim_detail::mtx());
    double p = loss_sim_detail::prob();
    if (p <= 0.0) return false;
    return std::uniform_real_distribution<double>(0.0, 1.0)(loss_sim_detail::rng()) < p;
}
