// loss_sim.h - fake packet loss for testing (Tahir)
// On one computer packets are almost never lost, so every received packet is dropped with
// probability p to prove that the reliable layer works. Set it with: ./peer --id 1 --port 5001 --loss 0.2
#pragma once
#include <atomic>
#include <random>

inline std::atomic<double>& sim_loss_ref() {
    static std::atomic<double> p{0.0};
    return p;
}

inline void sim_set_loss(double p) {
    if (p < 0.0) p = 0.0;
    if (p > 1.0) p = 1.0;
    sim_loss_ref() = p;
}

inline double sim_get_loss() { return sim_loss_ref(); }

inline bool sim_drop() {
    double p = sim_loss_ref();
    if (p <= 0.0) return false;
    thread_local std::mt19937 gen(std::random_device{}());
    std::uniform_real_distribution<double> d(0.0, 1.0);
    return d(gen) < p;
}
