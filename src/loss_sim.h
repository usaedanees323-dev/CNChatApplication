// loss_sim.h - M9: fake packet loss, used only for testing (owner: Tahir)
//
// Real networks lose packets. On one computer they almost never do, so we make them
// "disappear" on purpose to prove that the reliable layer (reliable.cpp) really works.
//
//   sim_set_loss(p)  : from now on, every packet this peer RECEIVES is thrown away with
//                      probability p (0.0 = never, 0.2 = 20 %, 1.0 = always)
//   sim_drop()       : reliable.cpp calls this for every received packet.
//                      true = pretend the packet was lost in the network.
//
// Set from the command line:  ./peer --id 1 --port 5001 --loss 0.2
#pragma once
#include <atomic>
#include <random>

inline std::atomic<double>& sim_loss_ref() {
    static std::atomic<double> p{0.0};          // one shared value for the whole program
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
    if (p <= 0.0) return false;                                  // loss switched off
    thread_local std::mt19937 gen(std::random_device{}());       // each thread has its own random numbers
    std::uniform_real_distribution<double> d(0.0, 1.0);          // a number between 0 and 1
    return d(gen) < p;                                           // below p -> drop it
}
