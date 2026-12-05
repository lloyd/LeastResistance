/* quant: exact integer quantities, a unit registry, registers and series. See quant.md. */
#ifndef QUANT_H
#define QUANT_H

#include <stdbool.h>
#include <stdint.h>

enum {
    QUANT_OK = 0,
    QUANT_INVALID = 1,
    QUANT_NOT_FOUND = 2,
    QUANT_CONFLICT = 3,
    QUANT_DENIED = 4,
    QUANT_BUSY = 5,
    QUANT_MISMATCH = 6,
    QUANT_INEXACT = 7,
    QUANT_INSUFFICIENT = 8,
    QUANT_OVERFLOW = 9,
    QUANT_FULL = 10,
};

/* Unit, dimension, register and series names are at most 16 bytes, so a
   buffer of QUANT_NAME_MAX + 1 holds any name the library returns. */
#define QUANT_NAME_MAX 16
/* A buffer of QUANT_TEXT_MAX + 1 holds any text from formatting a quantity. */
#define QUANT_TEXT_MAX 32
/* The most dimensions, and units in all, the store can hold. */
#define QUANT_DIMENSIONS_MAX 64
#define QUANT_UNITS_MAX 256

typedef struct quant_client quant_client;

/* An integer amount of a unit, passed by value. */
typedef struct {
    int64_t amount;
    char unit[QUANT_NAME_MAX + 1];
} quant_qty;

/* One name in a list. */
typedef struct {
    char name[QUANT_NAME_MAX + 1];
} quant_name;

/* Loads the store. Not counted as a call. Never NULL. */
quant_client *quant_connect(void);
void quant_disconnect(quant_client *c);

/* All dimension names, ascending, into out, which must hold QUANT_DIMENSIONS_MAX
   entries; how many goes to *count. */
int quant_@@qu_dimensions(quant_client *c, quant_name *out, int64_t *count);
/* The names of a dimension's units, ascending, into out, which must hold
   QUANT_UNITS_MAX entries; how many goes to *count. */
int quant_@@qu_units(quant_client *c, «const char *dimension», quant_name *out, int64_t *count);
/* The name of a unit's dimension goes to dimension (QUANT_NAME_MAX + 1 bytes). */
int quant_@@qu_dimension_of(quant_client *c, «const char *unit», char *dimension);
/* A unit's factor of its dimension's base unit goes to *num and *den. */
int quant_@@qu_factor(quant_client *c, «const char *unit», int64_t *num, int64_t *den);
/* The name of a dimension's base unit goes to unit (QUANT_NAME_MAX + 1 bytes). */
int quant_@@qu_base_unit(quant_client *c, «const char *dimension», char *unit);
/* Defines unit name as num/den of unit base. */
int quant_@@qu_define_unit(quant_client *c, «const char *name, const char *base, int64_t num, int64_t den»);
/* Creates a dimension whose base unit is the new unit. */
int quant_@@qu_define_dimension(quant_client *c, «const char *dimension, const char *unit»);
/* Removes a unit that nothing uses. */
int quant_@@qu_remove_unit(quant_client *c, «const char *name»);

/* The checked quantity goes to *out. */
int quant_@@qu_make(quant_client *c, «int64_t amount, const char *unit», quant_qty *out);
/* Reads "AMOUNT UNIT" into *out. */
int quant_@@qu_parse(quant_client *c, «const char *text», quant_qty *out);
/* Writes "AMOUNT UNIT" to text (QUANT_TEXT_MAX + 1 bytes). */
int quant_@@qu_format(quant_client *c, «quant_qty q», char *text);
/* q in another unit of its dimension, rounded by mode, goes to *out. */
int quant_@@qu_convert(quant_client *c, «quant_qty q, const char *unit, const char *mode», quant_qty *out);
/* a + b in a's unit goes to *out. */
int quant_@@qu_add(quant_client *c, «quant_qty a, quant_qty b», quant_qty *out);
/* a - b in a's unit goes to *out. */
int quant_@@qu_sub(quant_client *c, «quant_qty a, quant_qty b», quant_qty *out);
/* q * num / den in q's unit, rounded by mode, goes to *out. */
int quant_@@qu_scale(quant_client *c, «quant_qty q, int64_t num, int64_t den, const char *mode», quant_qty *out);
/* -1, 0 or 1 as a is less than, equal to or greater than b goes to *order. */
int quant_@@qu_compare(quant_client *c, «quant_qty a, quant_qty b», int64_t *order);

/* Sets a register, creating it if needed. */
int quant_@@qu_store(quant_client *c, «const char *name, quant_qty q»);
/* A register's quantity goes to *out. */
int quant_@@qu_load(quant_client *c, «const char *name», quant_qty *out);
/* Removes a register. */
int quant_@@qu_clear(quant_client *c, «const char *name»);
/* Whether a register exists goes to *found. */
int quant_@@qu_exists(quant_client *c, «const char *name», bool *found);
/* Up to limit register names with the prefix that sort after `after`,
   ascending, into out, which must hold limit entries; how many goes to *count. */
int quant_@@qu_registers(quant_client *c, «const char *prefix, const char *after, int64_t limit», quant_name *out,
                         int64_t *count);
/* Adds q to a register in the register's unit; the new quantity goes to *out. */
int quant_@@qu_deposit(quant_client *c, «const char *name, quant_qty q», quant_qty *out);
/* Subtracts q from a register in the register's unit; the new quantity goes to *out. */
int quant_@@qu_withdraw(quant_client *c, «const char *name, quant_qty q», quant_qty *out);
/* Converts a register's quantity to unit; the new quantity goes to *out. */
int quant_@@qu_rebase(quant_client *c, «const char *name, const char *unit, const char *mode», quant_qty *out);
/* Seals a register against writes. */
int quant_@@qu_seal(quant_client *c, «const char *name»);
/* Unseals a register. */
int quant_@@qu_unseal(quant_client *c, «const char *name»);

/* Appends a reading; its index goes to *index. */
int quant_@@qu_record(quant_client *c, «const char *series, quant_qty q», int64_t *index);
/* Up to limit readings from index start on into out, which must hold limit
   entries; how many goes to *count. */
int quant_@@qu_readings(quant_client *c, «const char *series, int64_t start, int64_t limit», quant_qty *out,
                        int64_t *count);
/* The number of readings in a series goes to *count. */
int quant_@@qu_series_length(quant_client *c, «const char *series», int64_t *count);
/* Keeps a series' first length readings. */
int quant_@@qu_truncate(quant_client *c, «const char *series, int64_t length»);

#endif
