/* gnss_sim.h - private: simulated GPS data (see gnss_sim.c) */
#pragma once
#include "gnss.h"

void gnss_sim_start(double lat, double lon, float alt, bool have_position);
void gnss_sim_step(gnss_state_t *st, uint32_t seconds_since_start);
