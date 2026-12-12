// log.h - tiny thread-safe line logger used by M5/M6/M7 (owner: Usaed)
#pragma once
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
inline void ulog(const std::string& s) {
    static std::mutex m;
    std::lock_guard<std::mutex> l(m);
    std::cout << s << std::endl;
}
#define ULOG(expr) do { std::ostringstream _o; _o << expr; ulog(_o.str()); } while (0)
