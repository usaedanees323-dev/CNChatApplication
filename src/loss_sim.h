// loss_sim.h - fake packet loss for testing (owner: Tahir, M9)
//
// *** STUB written by Ayaan so the reliable layer can be tested. ***
// Tahir: replace the body if you like, but keep the two function names
// (sim_set_loss, sim_drop) because src/reliable.cpp calls them.
#pragma once
#include <atomic>
#include <random>

inline std::atomic<double>& sim_loss_ref() {
    static std::atomic<double> p{0.0};
    return p;
}

// p = probability (0.0 .. 1.0) that a received packet is thrown away.
inline void sim_set_loss(double p) { sim_loss_ref() = p; }

// true = pretend this packet was lost in the network.
inline bool sim_drop() {
    double p = sim_loss_ref();
    if (p <= 0.0) return false;
    thread_local std::mt19937 gen(std::random_device{}());
    std::uniform_real_distribution<double> d(0.0, 1.0);
    return d(gen) < p;
}
