/*
 *  nmea.h  -  private to the gnss component: the NMEA sentence parser.
 */
#pragma once
#include <stdbool.h>
#include <time.h>
#include "gnss.h"

/** What one sentence told us, beyond updating the state. */
typedef struct {
    bool   have_utc;        /* an RMC with a valid date + time arrived */
    time_t utc;             /* ...this second (UTC)                    */
    bool   fix_valid;       /* RMC status 'A'                          */
    bool   was_rmc;
} nmea_result_t;

/** Check the "*hh" checksum at the end of a sentence. */
bool nmea_checksum_ok(const char *s);

/** Parse one sentence (without CR/LF) into `st`. Modifies `line`. */
bool nmea_parse(char *line, gnss_state_t *st, nmea_result_t *res);
