/*
 * libNovaDev - time.h
 *
 * Clocks, durations, sleeping, calendar conversion and timestamp
 * formatting/parsing:
 *
 *   - monotonic clock for measuring intervals (never jumps);
 *   - wall clock as nova_timestamp (seconds + nanoseconds since the Unix
 *     epoch, UTC, proleptic Gregorian calendar, no leap seconds);
 *   - conversion between timestamps and broken-down civil time in UTC, local
 *     time or any fixed UTC offset, implemented with exact integer
 *     arithmetic (years -999999..999999), independent of timegm/mktime;
 *   - RFC 3339 formatting and parsing, and a small locale-independent
 *     strftime-like formatter.
 *
 * Everything except local-time conversion is pure computation and
 * thread-safe. Local-time conversion uses the operating system's time zone
 * database through its thread-safe interfaces (localtime_r / localtime_s).
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef NOVADEV_TIME_H
#define NOVADEV_TIME_H

#include "core.h"

NOVA_BEGIN_DECLS

/* ========================================================================== */
/* Durations and the monotonic clock                                          */
/* ========================================================================== */

/** A signed duration in nanoseconds (+-292 years). */
typedef int64_t nova_duration;

#define NOVA_NANOSECOND ((nova_duration)1)
#define NOVA_MICROSECOND ((nova_duration)1000)
#define NOVA_MILLISECOND ((nova_duration)1000000)
#define NOVA_SECOND ((nova_duration)1000000000)
#define NOVA_MINUTE (60 * NOVA_SECOND)
#define NOVA_HOUR (60 * NOVA_MINUTE)

/**
 * Nanoseconds from an arbitrary fixed origin (typically boot). Never goes
 * backwards and is unaffected by wall-clock changes. Use for timeouts and
 * measurements, never for dates.
 */
NOVA_API uint64_t nova_time_monotonic_ns(void);

/** Resolution of the monotonic clock in nanoseconds (>= 1). */
NOVA_API uint64_t nova_time_monotonic_resolution_ns(void);

/**
 * Sleep for at least d (values <= 0 return immediately). Resumes after
 * signal interruptions until the full duration has passed. Actual sleeps
 * are rounded up to the OS timer granularity (1 ms on Windows).
 */
NOVA_API void nova_sleep(nova_duration d);

/** Interval measurement helper. */
typedef struct nova_stopwatch {
    uint64_t start_ns;
} nova_stopwatch;

NOVA_API nova_stopwatch nova_stopwatch_start(void);
NOVA_API nova_duration nova_stopwatch_elapsed(const nova_stopwatch *sw);
/** Return the elapsed time and restart the stopwatch. */
NOVA_API nova_duration nova_stopwatch_lap(nova_stopwatch *sw);

/**
 * Human-readable duration with three significant digits and a unit:
 * "850ns", "12.3us", "4.56ms", "1.20s", "3m25s", "2h05m". Negative values
 * get a leading '-'. snprintf semantics (returns the would-be length).
 */
NOVA_API int nova_duration_format(nova_duration d, char *buf, size_t size);

/* ========================================================================== */
/* Wall clock                                                                 */
/* ========================================================================== */

/** A point in time: seconds since 1970-01-01T00:00:00Z plus nanoseconds. */
typedef struct nova_timestamp {
    int64_t seconds;      /**< May be negative (before 1970). */
    uint32_t nanoseconds; /**< 0..999999999, always non-negative. */
} nova_timestamp;

/** Current wall-clock time (UTC). May jump if the system clock is set. */
NOVA_API nova_timestamp nova_time_now(void);

/** a - b as a duration (saturates at the int64 limits). */
NOVA_API nova_duration nova_timestamp_diff(nova_timestamp a, nova_timestamp b);

/** t + d (normalised). */
NOVA_API nova_timestamp nova_timestamp_add(nova_timestamp t, nova_duration d);

/** <0, 0, >0. */
NOVA_API int nova_timestamp_compare(nova_timestamp a, nova_timestamp b);

/** Milliseconds since the epoch (floor), convenient for interchange. */
NOVA_API int64_t nova_timestamp_to_unix_ms(nova_timestamp t);
NOVA_API nova_timestamp nova_timestamp_from_unix_ms(int64_t ms);

/* ========================================================================== */
/* Civil (calendar) time                                                      */
/* ========================================================================== */

/** Broken-down time in the proleptic Gregorian calendar. */
typedef struct nova_datetime {
    int32_t year;        /**< -999999 .. 999999 (0 = 1 BC). */
    int32_t month;       /**< 1..12 */
    int32_t day;         /**< 1..31 */
    int32_t hour;        /**< 0..23 */
    int32_t minute;      /**< 0..59 */
    int32_t second;      /**< 0..59 (leap seconds are not represented) */
    int32_t nanosecond;  /**< 0..999999999 */
    int32_t utc_offset;  /**< Seconds east of UTC (-86399..86399). */
    int32_t weekday;     /**< 0 = Sunday .. 6 (output only; ignored on input). */
    int32_t yearday;     /**< 1..366 (output only; ignored on input). */
} nova_datetime;

/** Civil time at a fixed UTC offset (seconds east, |offset| < 86400). */
NOVA_NODISCARD NOVA_API nova_status nova_time_to_datetime(nova_timestamp t, int32_t utc_offset, nova_datetime *out);

/** Civil time in UTC. */
NOVA_NODISCARD NOVA_API nova_status nova_time_to_utc(nova_timestamp t, nova_datetime *out);

/**
 * Civil time in the process's local time zone (as configured in the OS /
 * TZ variable), with utc_offset set to the offset in effect at t.
 * @return NOVA_ERR_OUT_OF_RANGE if the OS cannot represent t.
 */
NOVA_NODISCARD NOVA_API nova_status nova_time_to_local(nova_timestamp t, nova_datetime *out);

/**
 * The timestamp denoted by dt (using dt->utc_offset). Fields are validated
 * (including day-of-month for the given month and year).
 * @return NOVA_ERR_INVALID_ARGUMENT for out-of-range fields.
 */
NOVA_NODISCARD NOVA_API nova_status nova_time_from_datetime(const nova_datetime *dt, nova_timestamp *out);

NOVA_API bool nova_time_is_leap_year(int32_t year);
/** Days in a month (1..12) of a year; 0 for an invalid month. */
NOVA_API int nova_time_days_in_month(int32_t year, int32_t month);

/* ========================================================================== */
/* Formatting and parsing                                                     */
/* ========================================================================== */

/** Fraction digits for RFC 3339 output: exact counts or automatic. */
#define NOVA_TIME_FRACTION_AUTO (-1) /**< Shortest of 0, 3, 6 or 9 digits that is exact. */

/**
 * Format as RFC 3339, e.g. "2026-12-09T14:03:07.250Z" or
 * "2026-12-09T15:03:07+01:00". utc_offset 0 prints "Z".
 * @param fraction_digits 0..9 or NOVA_TIME_FRACTION_AUTO.
 * @return NOVA_OK, NOVA_ERR_BUFFER_TOO_SMALL (output truncated, still
 *         terminated; 36 bytes always suffice for years 0000-9999),
 *         NOVA_ERR_INVALID_ARGUMENT, or NOVA_ERR_OUT_OF_RANGE for years
 *         outside 0000..9999, which RFC 3339 cannot express.
 */
NOVA_API nova_status nova_time_format_rfc3339(nova_timestamp t, int32_t utc_offset, int fraction_digits, char *buf,
                                              size_t size);

/**
 * Parse an RFC 3339 date-time ("YYYY-MM-DDTHH:MM:SS[.frac](Z|+HH:MM|-HH:MM)",
 * 'T' may also be 't' or a space, 'Z' may be 'z'; fractions longer than 9
 * digits are truncated). The whole input must be consumed. A seconds value
 * of 60 (leap second) is accepted and mapped to :59.999999999.
 * @param utc_offset Optional: receives the offset written in the input.
 * @return NOVA_OK or NOVA_ERR_PARSE (error recorded with the column).
 */
NOVA_NODISCARD NOVA_API nova_status nova_time_parse_rfc3339(const char *text, size_t len, nova_timestamp *out,
                                                            int32_t *utc_offset);

/**
 * Locale-independent strftime subset (English names, ASCII output):
 *   %Y year (at least 4 digits)  %m month 01-12   %d day 01-31
 *   %H hour 00-23   %M minute   %S second   %j day of year 001-366
 *   %a Mon..Sun     %b Jan..Dec  %A / %B full names
 *   %3 %6 %9 milliseconds / microseconds / nanoseconds (digits only)
 *   %z +hhmm   %Z +hh:mm or "Z" for UTC   %s seconds since the epoch
 *   %%  a literal '%'
 * Unknown conversions are NOVA_ERR_INVALID_ARGUMENT.
 * @return NOVA_OK, NOVA_ERR_BUFFER_TOO_SMALL (truncated, terminated) or
 *         NOVA_ERR_INVALID_ARGUMENT.
 */
NOVA_API nova_status nova_time_format(const nova_datetime *dt, const char *format, char *buf, size_t size);

NOVA_END_DECLS

#endif /* NOVADEV_TIME_H */
