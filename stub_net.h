// stub_net.h - TEST ONLY: plain-UDP stand-ins for M2/M3 so M5-M7 can be tested before Ayaan's code exists.
#pragma once
#include "membership.h"
void stub_mem_add_static(PeerId id, const Addr& a);   // call before mem_start()
