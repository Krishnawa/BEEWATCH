/*
 * =============================================================================
 *  nmea.c  -  turning "$GNRMC,123519.00,A,1234.5678,N,..." into numbers
 * =============================================================================
 *
 *  An NMEA sentence is plain text:
 *      $ttSSS,field1,field2,...,fieldN*CS
 *  tt  = "talker": GP GPS, GL GLONASS, GA Galileo, GB BeiDou, GQ QZSS,
 *        GN = a combination of systems
 *  SSS = sentence type. We use four of them (switched on with "@BSSL 0x2D"):
 *      GGA  fix quality, satellites used, HDOP, altitude
 *      GSA  2D/3D mode, PDOP, which satellites are used
 *      GSV  satellites in view: number, elevation, azimuth, signal strength
 *      RMC  the "recommended minimum": time, date, valid?, lat, lon, speed
 *  CS  = XOR of every character between '$' and '*', in hex.
 *
 *  Empty fields (",,") are common when there is no fix; we keep them as ""
 *  so field numbers never shift.
 * =============================================================================
 */
#include "nmea.h"
#include "timekeeper.h"

#include <stdlib.h>
#include <string.h>

#define MAX_FIELDS 24

bool nmea_checksum_ok(const char *s)
{
    const char *star = strchr(s, '*');
    if (s[0] != '$' || !star || strlen(star) < 3) {
        return false;
    }
    uint8_t sum = 0;
    for (const char *p = s + 1; p < star; p++) {
        sum ^= (uint8_t)*p;
    }
    return sum == (uint8_t)strtol(star + 1, NULL, 16);
}

/* "ddmm.mmmm" + hemisphere -> signed degrees */
static double to_degrees(const char *v, const char *hemi)
{
    if (!*v) {
        return 0;
    }
    double raw = atof(v);
    int deg = (int)(raw / 100);
    double d = deg + (raw - deg * 100) / 60.0;
    return (*hemi == 'S' || *hemi == 'W') ? -d : d;
}

static int two(const char *p) { return (p[0] - '0') * 10 + (p[1] - '0'); }

static gnss_system_t system_from_talker(const char *t, int prn)
{
    if (t[0] == 'G' && t[1] == 'P') return (prn >= 33 && prn <= 64) ? GNSS_SYS_SBAS : GNSS_SYS_GPS;
    if (t[0] == 'G' && t[1] == 'L') return GNSS_SYS_GLONASS;
    if (t[0] == 'G' && t[1] == 'A') return GNSS_SYS_GALILEO;
    if ((t[0] == 'G' && t[1] == 'B') || (t[0] == 'B' && t[1] == 'D')) return GNSS_SYS_BEIDOU;
    if ((t[0] == 'G' && t[1] == 'Q') || (t[0] == 'Q' && t[1] == 'Z')) return GNSS_SYS_QZSS;
    /* GN or unknown: guess from the PRN range */
    if (prn >= 65 && prn <= 96) return GNSS_SYS_GLONASS;
    if (prn >= 33 && prn <= 64) return GNSS_SYS_SBAS;
    if (prn >= 193 && prn <= 202) return GNSS_SYS_QZSS;
    return GNSS_SYS_GPS;
}

/* NMEA 4.10 GSA "system ID" (last field) -> our enum */
static int system_from_id(int id)
{
    switch (id) {
    case 1: return GNSS_SYS_GPS;
    case 2: return GNSS_SYS_GLONASS;
    case 3: return GNSS_SYS_GALILEO;
    case 4: return GNSS_SYS_BEIDOU;
    case 5: return GNSS_SYS_QZSS;
    default: return -1;
    }
}

/* Satellites marked "used" are collected per GSA cycle. */
static uint16_t s_used_list[48];
static int      s_used_n;

static void parse_gsv(const char *talker, char **f, int n, gnss_state_t *st)
{
    /* $GPGSV,total_msgs,msg_no,sats_in_view, {prn,elev,az,snr} x up to 4 [,signal] */
    if (n < 4) {
        return;
    }
    int msg_no = atoi(f[2]);
    gnss_system_t talker_sys = system_from_talker(talker, 1);

    if (msg_no == 1) {
        /* First message of a new GSV group: forget this system's old list. */
        int w = 0;
        for (int i = 0; i < st->nsats; i++) {
            gnss_system_t s = st->sats[i].sys;
            bool same = (s == talker_sys) || (talker_sys == GNSS_SYS_GPS && s == GNSS_SYS_SBAS);
            if (!same) {
                st->sats[w++] = st->sats[i];
            }
        }
        st->nsats = (uint8_t)w;
    }
    /* Satellites come in groups of 4 fields. A trailing odd field is the
     * NMEA 4.10 "signal ID", which we ignore. */
    for (int i = 4; i + 3 < n; i += 4) {
        if (!*f[i] || st->nsats >= GNSS_MAX_SATS) {
            break;
        }
        int prn = atoi(f[i]);
        gnss_sat_t *s = &st->sats[st->nsats++];
        s->sys  = (uint8_t)system_from_talker(talker, prn);
        s->prn  = (uint8_t)prn;
        s->elev = (int8_t)atoi(f[i + 1]);
        s->az   = (uint16_t)atoi(f[i + 2]);
        s->snr  = (uint8_t)atoi(f[i + 3]);
        s->used = false;
        for (int k = 0; k < s_used_n; k++) {
            if ((s_used_list[k] >> 8) == s->sys && (s_used_list[k] & 0xFF) == s->prn) {
                s->used = true;
                break;
            }
        }
    }
    st->sats_in_view = st->nsats;
}

static void parse_gsa(char **f, int n, gnss_state_t *st)
{
    /* $GNGSA,mode1,mode2,prn x 12,PDOP,HDOP,VDOP[,systemID] */
    if (n < 18) {
        return;
    }
    int mode = atoi(f[2]);
    if (st->status >= GNSS_SEARCHING) {
        st->status = (mode == 3) ? GNSS_FIX_3D : (mode == 2) ? GNSS_FIX_2D : GNSS_SEARCHING;
    }
    if (*f[15]) {
        st->pdop = (float)atof(f[15]);
    }
    int sys_id = (n >= 19 && *f[18]) ? system_from_id(atoi(f[18])) : -1;

    /* GPS (or the first system) starts a new cycle of GSA sentences. */
    if (sys_id <= GNSS_SYS_GPS) {
        s_used_n = 0;
        memset(st->used_per_sys, 0, sizeof(st->used_per_sys));
    }
    for (int i = 3; i < 15; i++) {
        if (!*f[i] || s_used_n >= 48) {
            continue;
        }
        int prn = atoi(f[i]);
        int sys = sys_id >= 0 ? sys_id : (int)system_from_talker("GN", prn);
        if (sys == GNSS_SYS_GPS && prn >= 33 && prn <= 64) {
            sys = GNSS_SYS_SBAS;
        }
        s_used_list[s_used_n++] = (uint16_t)((sys << 8) | (prn & 0xFF));
        st->used_per_sys[sys]++;
    }
    /* Refresh the "used" marks on satellites we already know. */
    for (int i = 0; i < st->nsats; i++) {
        gnss_sat_t *s = &st->sats[i];
        if (sys_id >= 0 && s->sys != sys_id) {
            continue;
        }
        s->used = false;
        for (int k = 0; k < s_used_n; k++) {
            if ((s_used_list[k] >> 8) == s->sys && (s_used_list[k] & 0xFF) == s->prn) {
                s->used = true;
            }
        }
    }
}

bool nmea_parse(char *line, gnss_state_t *st, nmea_result_t *res)
{
    memset(res, 0, sizeof(*res));
    if (!nmea_checksum_ok(line)) {
        st->nmea_bad++;
        return false;
    }
    st->nmea_ok++;
    *strchr(line, '*') = '\0';

    char *f[MAX_FIELDS];
    int n = 0;
    f[n++] = line;
    for (char *p = line; *p && n < MAX_FIELDS; p++) {
        if (*p == ',') {
            *p = '\0';
            f[n++] = p + 1;
        }
    }
    if (strlen(f[0]) < 6) {
        return false;
    }
    const char *talker = f[0] + 1;          /* skip '$' */
    const char *type   = f[0] + 3;

    if (strcmp(type, "GGA") == 0 && n >= 10) {
        st->sats_used = (uint8_t)atoi(f[7]);
        if (*f[8]) st->hdop  = (float)atof(f[8]);
        if (*f[9]) st->alt_m = (float)atof(f[9]);
    } else if (strcmp(type, "GSA") == 0) {
        parse_gsa(f, n, st);
    } else if (strcmp(type, "GSV") == 0) {
        parse_gsv(talker, f, n, st);
    } else if (strcmp(type, "RMC") == 0 && n >= 10) {
        res->was_rmc = true;
        res->fix_valid = (f[2][0] == 'A');
        if (res->fix_valid) {
            st->lat = to_degrees(f[3], f[4]);
            st->lon = to_degrees(f[5], f[6]);
            st->speed_kmh  = *f[7] ? (float)(atof(f[7]) * 1.852) : 0.0f;   /* knots -> km/h */
            st->course_deg = *f[8] ? (float)atof(f[8]) : 0.0f;
        }
        /* Time "hhmmss.ss" in f[1], date "ddmmyy" in f[9]. */
        if (strlen(f[1]) >= 6 && strlen(f[9]) == 6) {
            int y = 2000 + two(f[9] + 4);
            if (y >= 2024) {
                res->have_utc = true;
                res->utc = (time_t)(days_from_civil(y, two(f[9] + 2), two(f[9])) * 86400
                                    + two(f[1]) * 3600 + two(f[1] + 2) * 60 + two(f[1] + 4));
            }
        }
    }
    return true;
}
