/* cronicle: bookable resources on the Cronicle calendar. See cronicle.md. */
#ifndef CRONICLE_H
#define CRONICLE_H

#include <stdbool.h>
#include <stdint.h>

enum {
    CRONICLE_OK = 0,
    CRONICLE_INVALID = 1,
    CRONICLE_NOT_FOUND = 2,
    CRONICLE_CONFLICT = 3,
    CRONICLE_BLOCKED = 4,
    CRONICLE_OUTSIDE = 5,
    CRONICLE_REFUSED = 6,
};

/* Names are at most 16 bytes, so CRONICLE_NAME_MAX + 1 holds any. */
#define CRONICLE_NAME_MAX 16
/* Every text result (dates, times, stamps, holiday names) fits in this many bytes, NUL included. */
#define CRONICLE_TEXT_MAX 32
/* Every list result holds at most this many entries; the store never holds more
   resources, or more blackouts on one resource. */
#define CRONICLE_LIST_MAX 512

typedef struct cronicle_client cronicle_client;

/* A day of the Cronicle calendar; month 14 is the fold. */
typedef struct {
    int64_t year, month, day;
} cronicle_date;

/* One booking of a resource, from start up to stop. */
typedef struct {
    int64_t id;
    char resource[CRONICLE_NAME_MAX + 1];
    int64_t start, stop;
    char who[CRONICLE_NAME_MAX + 1];
} cronicle_booking;

typedef struct {
    cronicle_date date;
    char name[CRONICLE_NAME_MAX + 1];
} cronicle_holiday;

/* From start up to, not including, stop. */
typedef struct {
    int64_t start, stop;
} cronicle_span;

typedef struct {
    char name[CRONICLE_NAME_MAX + 1];
} cronicle_name;

/* Loads the store. Not counted as a call. Never NULL. */
cronicle_client *cronicle_connect(void);
void cronicle_disconnect(cronicle_client *c);

/* Text results go to out, which holds CRONICLE_TEXT_MAX bytes. List results go
   to out, which holds CRONICLE_LIST_MAX entries, and their length to *n_out. */

/* The date, if it exists. */
int cronicle_@@cr_date(cronicle_client *c, «int64_t year, int64_t month, int64_t day», cronicle_date *out);
/* Parses Y.MM.DD text. */
int cronicle_@@cr_parse_date(cronicle_client *c, «const char *text», cronicle_date *out);
/* The Y.MM.DD text of a date. */
int cronicle_@@cr_format_date(cronicle_client *c, «cronicle_date date», char *out);
/* The date's day number. */
int cronicle_@@cr_day_number(cronicle_client *c, «cronicle_date date», int64_t *out);
/* The date with a day number. */
int cronicle_@@cr_date_of(cronicle_client *c, «int64_t day», cronicle_date *out);
/* The weekday, 0 to 8. */
int cronicle_@@cr_weekday(cronicle_client *c, «cronicle_date date», int64_t *out);
/* The date days later. */
int cronicle_@@cr_add_days(cronicle_client *c, «cronicle_date date, int64_t days», cronicle_date *out);
/* The same day months later. */
int cronicle_@@cr_add_months(cronicle_client *c, «cronicle_date date, int64_t months», cronicle_date *out);
/* The day number of last minus that of first. */
int cronicle_@@cr_days_between(cronicle_client *c, «cronicle_date first, cronicle_date last», int64_t *out);
/* The number of days in a month; month 14 is the fold. */
int cronicle_@@cr_month_length(cronicle_client *c, «int64_t year, int64_t month», int64_t *out);
/* The number of days in a year. */
int cronicle_@@cr_year_length(cronicle_client *c, «int64_t year», int64_t *out);
/* The first date on or after date with the weekday. */
int cronicle_@@cr_next_weekday(cronicle_client *c, «cronicle_date date, int64_t weekday», cronicle_date *out);
/* Parses HH:MM text into a minute; 20:00 is 1000. */
int cronicle_@@cr_parse_time(cronicle_client *c, «const char *text», int64_t *out);
/* The HH:MM text of a minute from 0 to 1000. */
int cronicle_@@cr_format_time(cronicle_client *c, «int64_t minute», char *out);
/* The stamp of a minute on a date. */
int cronicle_@@cr_stamp(cronicle_client *c, «cronicle_date date, int64_t minute», int64_t *out);
/* The date a stamp falls on. */
int cronicle_@@cr_stamp_date(cronicle_client *c, «int64_t stamp», cronicle_date *out);
/* The Y.MM.DD@HH:MM text of a stamp. */
int cronicle_@@cr_format_stamp(cronicle_client *c, «int64_t stamp», char *out);
/* Parses Y.MM.DD@HH:MM text into a stamp. */
int cronicle_@@cr_parse_stamp(cronicle_client *c, «const char *text», int64_t *out);
/* The first count dates on or after first that a rule picks. */
int cronicle_@@cr_occurrences(cronicle_client *c, «const char *rule, cronicle_date first, int64_t count»,
                              cronicle_date *out, int64_t *n_out);

/* The name of the holiday on a date. */
int cronicle_@@cr_holiday(cronicle_client *c, «cronicle_date date», char *out);
/* Every holiday in a year, in date order. */
int cronicle_@@cr_holidays(cronicle_client *c, «int64_t year», cronicle_holiday *out, int64_t *n_out);
/* Makes a date a holiday. */
int cronicle_@@cr_add_holiday(cronicle_client *c, «cronicle_date date, const char *name»);

/* Adds a resource with no rest days. */
int cronicle_@@cr_add_resource(cronicle_client *c, «const char *name, int64_t opens, int64_t closes»);
/* Every resource name, ascending. */
int cronicle_@@cr_resources(cronicle_client *c, cronicle_name *out, int64_t *n_out);
/* A resource's opening and closing minute. */
int cronicle_@@cr_hours(cronicle_client *c, «const char *name», int64_t *opens, int64_t *closes);
/* Changes a resource's opening hours. */
int cronicle_@@cr_set_hours(cronicle_client *c, «const char *name, int64_t opens, int64_t closes»);
/* A resource's rest weekdays, ascending. */
int cronicle_@@cr_rest_days(cronicle_client *c, «const char *name», int64_t *out, int64_t *n_out);
/* Makes a weekday a rest day or a working day. */
int cronicle_@@cr_set_rest(cronicle_client *c, «const char *name, int64_t weekday, bool resting»);
/* Removes a resource that has no bookings. */
int cronicle_@@cr_remove_resource(cronicle_client *c, «const char *name»);
/* Blacks out a resource from since up to till. */
int cronicle_@@cr_add_blackout(cronicle_client *c, «const char *resource, int64_t since, int64_t till»);
/* A resource's blackouts, ascending. */
int cronicle_@@cr_blackouts(cronicle_client *c, «const char *resource», cronicle_span *out, int64_t *n_out);
/* Removes the blackout that starts at since. */
int cronicle_@@cr_lift_blackout(cronicle_client *c, «const char *resource, int64_t since»);

/* Books a resource from start up to stop; the new id goes to *id. */
int cronicle_@@cr_book(cronicle_client *c, «const char *resource, int64_t start, int64_t stop, const char *who»,
                       int64_t *id);
/* Removes a booking. */
int cronicle_@@cr_cancel(cronicle_client *c, «int64_t id»);
/* The booking with an id. */
int cronicle_@@cr_booking(cronicle_client *c, «int64_t id», cronicle_booking *out);
/* Up to limit bookings starting from since up to till, ascending; out holds limit entries. */
int cronicle_@@cr_bookings(cronicle_client *c, «const char *resource, int64_t since, int64_t till, int64_t limit»,
                           cronicle_booking *out, int64_t *n_out);
/* Runs the checks of booking a span without writing anything. */
int cronicle_@@cr_check(cronicle_client *c, «const char *resource, int64_t start, int64_t stop»);
/* The free windows of a resource on a date. */
int cronicle_@@cr_free_windows(cronicle_client *c, «const char *resource, cronicle_date date», cronicle_span *out,
                               int64_t *n_out);
/* The earliest stamp from since where length minutes would fit. */
int cronicle_@@cr_first_fit(cronicle_client *c, «const char *resource, int64_t since, int64_t length», int64_t *out);
/* Moves a booking to a new start, keeping its length. */
int cronicle_@@cr_move(cronicle_client *c, «int64_t id, int64_t start»);

#endif
