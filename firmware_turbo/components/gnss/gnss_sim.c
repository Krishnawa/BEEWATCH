/*
 * =============================================================================
 *  gnss_sim.c  -  a pretend GPS ride, for testing screens without a sky view
 * =============================================================================
 *  Switch it on with Settings > "GPS demo", or "SIM ON" from the phone app.
 *  While it runs the real receiver stays OFF and gnss_get() returns this
 *  instead: a ride around a 900 m loop near the last known position, speed
 *  20-75 km/h, gently changing altitude, and 16 satellites crossing the sky.
 *  The state has simulated = true so nothing confuses it with a real fix
 *  (the clock is never set from it). The logger still stores points, with
 *  a demo flag, so the phone app's map and journeys can be tried out too.
 * =============================================================================
 */
#include "gnss_sim.h"

#include <math.h>
#include <string.h>

#define PI_F 3.14159265f

/* 16 made-up satellites: system, number, orbit phase, how fast it crosses */
static const struct { uint8_t sys, prn; float phase, rate, tilt; } SATS[] = {
    { GNSS_SYS_GPS, 3, 0.1f, 0.010f, 1.0f },     { GNSS_SYS_GPS, 7, 1.4f, 0.012f, 0.8f },
    { GNSS_SYS_GPS, 11, 2.6f, 0.009f, 1.2f },    { GNSS_SYS_GPS, 16, 4.0f, 0.011f, 0.9f },
    { GNSS_SYS_GPS, 22, 5.1f, 0.008f, 1.1f },    { GNSS_SYS_GPS, 27, 3.3f, 0.013f, 0.7f },
    { GNSS_SYS_GLONASS, 68, 0.7f, 0.010f, 1.0f },{ GNSS_SYS_GLONASS, 75, 2.0f, 0.012f, 0.9f },
    { GNSS_SYS_GLONASS, 82, 4.6f, 0.009f, 1.2f },{ GNSS_SYS_GALILEO, 5, 1.1f, 0.008f, 1.0f },
    { GNSS_SYS_GALILEO, 12, 3.0f, 0.011f, 0.8f },{ GNSS_SYS_GALILEO, 30, 5.6f, 0.010f, 1.1f },
    { GNSS_SYS_QZSS, 194, 0.4f, 0.002f, 1.3f },  { GNSS_SYS_QZSS, 199, 2.9f, 0.002f, 1.2f },
    { GNSS_SYS_SBAS, 127, 1.9f, 0.000f, 0.6f },  { GNSS_SYS_GPS, 31, 0.9f, 0.014f, 0.6f },
};
#define NSIM ((int)(sizeof(SATS) / sizeof(SATS[0])))

static double s_lat0 = 12.9716, s_lon0 = 77.5946;   /* default: Bengaluru */
static float  s_alt0 = 920.0f;
static float  s_dist;                                 /* metres along the loop */

void gnss_sim_start(double lat, double lon, float alt, bool have)
{
    if (have) {
        s_lat0 = lat;
        s_lon0 = lon;
        s_alt0 = alt;
    }
    s_dist = 0;
}

void gnss_sim_step(gnss_state_t *st, uint32_t t)
{
    /* first 5 seconds: "searching", satellites appearing */
    bool fixed = t >= 5;

    /* speed wobbles between ~20 and ~75 km/h, with a stop now and then */
    float spd = 47.0f + 28.0f * sinf((float)t * 0.045f) * cosf((float)t * 0.011f);
    if ((t / 40) % 6 == 5) spd = 0;                   /* "traffic light" */
    if (spd < 0) spd = 0;
    s_dist += spd / 3.6f;

    /* position on a 900 m wide oval loop */
    const float R = 450.0f;
    float a = s_dist / R;                              /* radians around */
    float north = R * sinf(a) * 0.7f, east = R * (1.0f - cosf(a));
    double mlat = 111320.0, mlon = 111320.0 * cos(s_lat0 * PI_F / 180.0);
    float dn = R * cosf(a) * 0.7f, de = R * sinf(a);  /* direction of travel */
    float course = atan2f(de, dn) * 180.0f / PI_F;
    if (course < 0) course += 360.0f;

    st->simulated = true;
    st->status = fixed ? GNSS_FIX_3D : GNSS_SEARCHING;
    st->lat = s_lat0 + north / mlat;
    st->lon = s_lon0 + east / mlon;
    st->alt_m = s_alt0 + 35.0f * sinf(a * 2.0f) + 8.0f * sinf((float)t * 0.2f);
    st->speed_kmh = fixed ? spd : 0;
    st->course_deg = course;
    st->hdop = fixed ? 0.8f + 0.3f * sinf((float)t * 0.07f) : 99.0f;
    st->pdop = st->hdop * 1.6f;

    memset(st->used_per_sys, 0, sizeof(st->used_per_sys));
    st->nsats = 0;
    st->sats_used = 0;
    for (int i = 0; i < NSIM && st->nsats < GNSS_MAX_SATS; i++) {
        float ph = SATS[i].phase + SATS[i].rate * (float)t;
        float el = 90.0f * sinf(ph) * SATS[i].tilt;
        if (el < 3.0f) continue;                       /* below the horizon */
        if (el > 88.0f) el = 88.0f;
        gnss_sat_t *s = &st->sats[st->nsats++];
        s->sys = SATS[i].sys;
        s->prn = SATS[i].prn;
        s->elev = (int8_t)el;
        s->az = (uint16_t)((int)(ph * 57.3f * 1.7f + i * 37) % 360);
        int appear = (int)t * 3 - i * 2;               /* fade in while searching */
        int snr = 18 + (int)(el * 0.28f) + (int)(4 * sinf((float)t * 0.3f + i));
        s->snr = (uint8_t)(appear < 0 ? 0 : (snr > appear ? appear : snr));
        s->used = fixed && s->snr >= 25 && el > 10.0f;
        if (s->used) {
            st->sats_used++;
            st->used_per_sys[s->sys]++;
        }
    }
    st->sats_in_view = st->nsats;
    if (fixed) {
        st->fix_utc = time(NULL);
        if (st->ttff_s < 0) st->ttff_s = (int32_t)t;
    }
}
