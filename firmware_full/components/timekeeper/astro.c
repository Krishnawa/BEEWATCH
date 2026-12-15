/*
 * =============================================================================
 *  astro.c  -  sunrise, sunset and moon phase
 * =============================================================================
 *  Sun: the NOAA "sunrise equation" (accurate to about a minute, which is
 *  plenty for a watch). Moon: days since a known new moon, divided by the
 *  average lunar month (29.53 days).
 * =============================================================================
 */
#include "timekeeper.h"
#include <math.h>

#define DEG2RAD (M_PI / 180.0)
#define RAD2DEG (180.0 / M_PI)

int64_t days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}

bool astro_sun_times(double lat, double lon, int year, int month, int day,
                     int16_t tz_offset_min, int *rise_min, int *set_min)
{
    /* Julian day number at noon of the date. */
    double jd = (double)days_from_civil(year, month, day) + 2440587.5 + 0.5;
    double n = jd - 2451545.0 + 0.0008;              /* days since J2000 */
    double jstar = n - lon / 360.0;                   /* mean solar noon */
    double M = fmod(357.5291 + 0.98560028 * jstar, 360.0);
    double C = 1.9148 * sin(M * DEG2RAD) + 0.0200 * sin(2 * M * DEG2RAD)
             + 0.0003 * sin(3 * M * DEG2RAD);         /* equation of centre */
    double lambda = fmod(M + C + 180.0 + 102.9372, 360.0);
    double jtransit = 2451545.0 + jstar + 0.0053 * sin(M * DEG2RAD)
                    - 0.0069 * sin(2 * lambda * DEG2RAD);
    double decl = asin(sin(lambda * DEG2RAD) * sin(23.4397 * DEG2RAD));
    /* -0.833 deg: the sun's radius plus air refraction. */
    double cosw = (sin(-0.833 * DEG2RAD) - sin(lat * DEG2RAD) * sin(decl))
                / (cos(lat * DEG2RAD) * cos(decl));
    if (cosw < -1.0 || cosw > 1.0) {
        return false;
    }
    double w = acos(cosw) * RAD2DEG;
    double jrise = jtransit - w / 360.0;
    double jset  = jtransit + w / 360.0;

    /* Julian date -> minutes after local midnight. */
    double midnight_jd = (double)days_from_civil(year, month, day) + 2440587.5;
    *rise_min = (int)lround((jrise - midnight_jd) * 1440.0) + tz_offset_min;
    *set_min  = (int)lround((jset  - midnight_jd) * 1440.0) + tz_offset_min;
    *rise_min = ((*rise_min % 1440) + 1440) % 1440;
    *set_min  = ((*set_min  % 1440) + 1440) % 1440;
    return true;
}

double astro_moon_phase(time_t utc)
{
    /* Known new moon: 2000-01-06 18:14 UTC = 947182440. */
    const double synodic = 29.530588853 * 86400.0;
    double p = fmod((double)utc - 947182440.0, synodic) / synodic;
    return p < 0 ? p + 1.0 : p;
}

double astro_moon_illumination(double phase)
{
    return (1.0 - cos(2.0 * M_PI * phase)) / 2.0;
}

const char *astro_moon_name(double p)
{
    if (p < 0.03 || p >= 0.97) return "New moon";
    if (p < 0.22) return "Waxing crescent";
    if (p < 0.28) return "First quarter";
    if (p < 0.47) return "Waxing gibbous";
    if (p < 0.53) return "Full moon";
    if (p < 0.72) return "Waning gibbous";
    if (p < 0.78) return "Last quarter";
    return "Waning crescent";
}
