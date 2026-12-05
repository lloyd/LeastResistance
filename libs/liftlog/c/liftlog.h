/* liftlog: the client for a workout-logging site. See liftlog.md. */
#ifndef LIFTLOG_H
#define LIFTLOG_H

#include <stdbool.h>
#include <stdint.h>

enum {
    LIFTLOG_OK = 0,
    LIFTLOG_INVALID = 1,
    LIFTLOG_NOT_FOUND = 2,
    LIFTLOG_CONFLICT = 3,
    LIFTLOG_DENIED = 4,
    LIFTLOG_UNAUTHORIZED = 5,
    LIFTLOG_EXPIRED = 6,
    LIFTLOG_RATE_LIMITED = 7,
    LIFTLOG_RETRYABLE = 8,
    LIFTLOG_FAILED = 9,
};

/* Text limits, in bytes, without the terminating NUL. Slugs are handles,
   exercise names, groups, club names, tags, roles, kinds and states; words
   are passwords, display names, titles and keys. A buffer of N_MAX + 1
   bytes holds any value. */
#define LIFTLOG_SLUG_MAX 24
#define LIFTLOG_WORD_MAX 32
#define LIFTLOG_TEXT_MAX 140
#define LIFTLOG_TOKEN_MAX 23
#define LIFTLOG_CURSOR_MAX 23

/* Count limits: a page holds at most LIFTLOG_PAGE_MAX items, a batch read
   takes at most LIFTLOG_BATCH_MAX ids (LIFTLOG_SET_BATCH_MAX for sets), a
   workout or upload holds at most LIFTLOG_SETS_MAX sets or lines and a
   workout at most LIFTLOG_TAGS_MAX tags. */
#define LIFTLOG_PAGE_MAX 50
#define LIFTLOG_BATCH_MAX 50
#define LIFTLOG_SET_BATCH_MAX 20
#define LIFTLOG_SETS_MAX 50
#define LIFTLOG_TAGS_MAX 8

typedef struct liftlog_client liftlog_client;

typedef char liftlog_slug[LIFTLOG_SLUG_MAX + 1];

typedef struct {
    int64_t id;
    char handle[LIFTLOG_SLUG_MAX + 1];
    char name[LIFTLOG_WORD_MAX + 1];
    bool hidden;
} liftlog_athlete;

typedef struct {
    int64_t workouts;
    int64_t sets;
    int64_t volume;
    int64_t records;
} liftlog_stats;

typedef struct {
    int64_t id;
    char name[LIFTLOG_SLUG_MAX + 1];
    char group[LIFTLOG_SLUG_MAX + 1];
} liftlog_exercise;

/* key is empty when the workout has none; sets counts its sets. */
typedef struct {
    int64_t id;
    int64_t athlete;
    int64_t day;
    char title[LIFTLOG_WORD_MAX + 1];
    char key[LIFTLOG_WORD_MAX + 1];
    int64_t sets;
} liftlog_workout;

typedef struct {
    int64_t id;
    int64_t workout;
    int64_t exercise;
    int64_t grams;
    int64_t reps;
} liftlog_set;

typedef struct {
    int64_t id;
    int64_t athlete;
    int64_t exercise;
    int64_t grams;
    int64_t reps;
    int64_t day;
    int64_t workout;
} liftlog_record;

/* members counts them. */
typedef struct {
    int64_t id;
    char name[LIFTLOG_SLUG_MAX + 1];
    int64_t owner;
    bool open;
    int64_t members;
} liftlog_club;

typedef struct {
    int64_t athlete;
    char role[LIFTLOG_SLUG_MAX + 1];
    int64_t since;
} liftlog_member;

typedef struct {
    int64_t id;
    int64_t author;
    char kind[LIFTLOG_SLUG_MAX + 1];
    int64_t target;
    int64_t day;
    char text[LIFTLOG_TEXT_MAX + 1];
} liftlog_comment;

/* lines counts the lines waiting to be committed. */
typedef struct {
    int64_t id;
    int64_t day;
    char title[LIFTLOG_WORD_MAX + 1];
    char key[LIFTLOG_WORD_MAX + 1];
    char state[LIFTLOG_SLUG_MAX + 1];
    int64_t workout;
    int64_t lines;
} liftlog_upload;

/* Loads the site. Not counted as a call. Never NULL. */
liftlog_client *liftlog_connect(void);
void liftlog_disconnect(liftlog_client *c);

/* Results go to the pointers after the inputs, and only on success. A
   function returning a page fills out[0..*count) (out must hold limit items)
   and writes the next cursor to next (LIFTLOG_CURSOR_MAX + 1 bytes, empty
   after the last page). A batch read takes ids[0..n) and fills
   out[0..*count) (out must hold n items, or LIFTLOG_SET_BATCH_MAX *
   LIFTLOG_SETS_MAX sets). */

/* Sessions and the site. */
int liftlog_@@ll_register(liftlog_client *c, «const char *handle, const char *password, const char *name», int64_t *id);
/* token must hold LIFTLOG_TOKEN_MAX + 1 bytes. */
int liftlog_@@ll_login(liftlog_client *c, «const char *handle, const char *password», char *token);
int liftlog_@@ll_logout(liftlog_client *c, «const char *token»);
int liftlog_@@ll_whoami(liftlog_client *c, «const char *token», int64_t *athlete);
int liftlog_@@ll_today(liftlog_client *c, «const char *token», int64_t *day);
int liftlog_@@ll_quota(liftlog_client *c, «const char *token», int64_t *count);
int liftlog_@@ll_retry_after(liftlog_client *c, «const char *token», int64_t *ticks);
int liftlog_@@ll_wait(liftlog_client *c, «const char *token, int64_t ticks»);

/* Athletes. */
int liftlog_@@ll_athlete_get(liftlog_client *c, «const char *token, int64_t athlete», liftlog_athlete *out);
int liftlog_@@ll_athlete_find(liftlog_client *c, «const char *token, const char *handle», liftlog_athlete *out);
int liftlog_@@ll_athletes_get_many(liftlog_client *c, «const char *token, const int64_t *ids, int64_t n», liftlog_athlete *out,
                                   int64_t *count);
int liftlog_@@ll_athletes_list(liftlog_client *c, «const char *token, const char *cursor, int64_t limit», liftlog_athlete *out,
                               int64_t *count, char *next);
int liftlog_@@ll_athletes_search(liftlog_client *c, «const char *token, const char *prefix, const char *cursor, int64_t limit»,
                                 liftlog_athlete *out, int64_t *count, char *next);
int liftlog_@@ll_athlete_rename(liftlog_client *c, «const char *token, const char *name»);
int liftlog_@@ll_athlete_set_hidden(liftlog_client *c, «const char *token, bool hidden»);
int liftlog_@@ll_athlete_stats(liftlog_client *c, «const char *token, int64_t athlete», liftlog_stats *out);

/* Exercises. */
int liftlog_@@ll_exercise_get(liftlog_client *c, «const char *token, int64_t exercise», liftlog_exercise *out);
int liftlog_@@ll_exercise_find(liftlog_client *c, «const char *token, const char *name», liftlog_exercise *out);
int liftlog_@@ll_exercises_get_many(liftlog_client *c, «const char *token, const int64_t *ids, int64_t n», liftlog_exercise *out,
                                    int64_t *count);
int liftlog_@@ll_exercises_list(liftlog_client *c, «const char *token, const char *cursor, int64_t limit», liftlog_exercise *out,
                                int64_t *count, char *next);
int liftlog_@@ll_exercises_in_group(liftlog_client *c, «const char *token, const char *group, const char *cursor, int64_t limit»,
                                    liftlog_exercise *out, int64_t *count, char *next);
int liftlog_@@ll_exercise_create(liftlog_client *c, «const char *token, const char *name, const char *group», int64_t *id);

/* Workouts. */
int liftlog_@@ll_workout_create(liftlog_client *c, «const char *token, int64_t day, const char *title», int64_t *id);
int liftlog_@@ll_workout_get(liftlog_client *c, «const char *token, int64_t workout», liftlog_workout *out);
int liftlog_@@ll_workout_find(liftlog_client *c, «const char *token, int64_t athlete, const char *key», liftlog_workout *out);
int liftlog_@@ll_workouts_get_many(liftlog_client *c, «const char *token, const int64_t *ids, int64_t n», liftlog_workout *out,
                                   int64_t *count);
int liftlog_@@ll_workouts_list(liftlog_client *c,
                               «const char *token, int64_t athlete, int64_t first, int64_t last, const char *cursor, int64_t limit»,
                               liftlog_workout *out, int64_t *count, char *next);
int liftlog_@@ll_feed(liftlog_client *c, «const char *token, const char *cursor, int64_t limit», liftlog_workout *out, int64_t *count,
                      char *next);
int liftlog_@@ll_workout_rename(liftlog_client *c, «const char *token, int64_t workout, const char *title»);
int liftlog_@@ll_workout_move(liftlog_client *c, «const char *token, int64_t workout, int64_t day»);
int liftlog_@@ll_workout_delete(liftlog_client *c, «const char *token, int64_t workout»);
int liftlog_@@ll_workout_copy(liftlog_client *c, «const char *token, int64_t workout, int64_t day», int64_t *id);
int liftlog_@@ll_workout_tag(liftlog_client *c, «const char *token, int64_t workout, const char *tag»);
int liftlog_@@ll_workout_untag(liftlog_client *c, «const char *token, int64_t workout, const char *tag»);
/* out must hold LIFTLOG_TAGS_MAX tags. */
int liftlog_@@ll_workout_tags(liftlog_client *c, «const char *token, int64_t workout», liftlog_slug *out, int64_t *count);
int liftlog_@@ll_workouts_tagged(liftlog_client *c, «const char *token, int64_t athlete, const char *tag, const char *cursor, int64_t limit»,
                                 liftlog_workout *out, int64_t *count, char *next);

/* Sets. */
int liftlog_@@ll_set_add(liftlog_client *c, «const char *token, int64_t workout, int64_t exercise, int64_t grams, int64_t reps»,
                         int64_t *id);
int liftlog_@@ll_set_get(liftlog_client *c, «const char *token, int64_t set», liftlog_set *out);
int liftlog_@@ll_set_update(liftlog_client *c, «const char *token, int64_t set, int64_t grams, int64_t reps»);
int liftlog_@@ll_set_delete(liftlog_client *c, «const char *token, int64_t set»);
int liftlog_@@ll_sets_list(liftlog_client *c, «const char *token, int64_t workout, const char *cursor, int64_t limit», liftlog_set *out,
                           int64_t *count, char *next);
int liftlog_@@ll_sets_for_workouts(liftlog_client *c, «const char *token, const int64_t *ids, int64_t n», liftlog_set *out,
                                   int64_t *count);
int liftlog_@@ll_sets_by_exercise(liftlog_client *c,
                                  «const char *token, int64_t athlete, int64_t exercise, const char *cursor, int64_t limit»,
                                  liftlog_set *out, int64_t *count, char *next);

/* Personal records. */
int liftlog_@@ll_record_get(liftlog_client *c, «const char *token, int64_t record», liftlog_record *out);
int liftlog_@@ll_record_find(liftlog_client *c, «const char *token, int64_t athlete, int64_t exercise», liftlog_record *out);
int liftlog_@@ll_records_get_many(liftlog_client *c, «const char *token, const int64_t *ids, int64_t n», liftlog_record *out,
                                  int64_t *count);
int liftlog_@@ll_records_list(liftlog_client *c, «const char *token, int64_t athlete, const char *cursor, int64_t limit»,
                              liftlog_record *out, int64_t *count, char *next);
int liftlog_@@ll_records_since(liftlog_client *c, «const char *token, int64_t athlete, int64_t day, const char *cursor, int64_t limit»,
                               liftlog_record *out, int64_t *count, char *next);

/* Clubs. */
int liftlog_@@ll_club_create(liftlog_client *c, «const char *token, const char *name, bool open», int64_t *id);
int liftlog_@@ll_club_get(liftlog_client *c, «const char *token, int64_t club», liftlog_club *out);
int liftlog_@@ll_club_find(liftlog_client *c, «const char *token, const char *name», liftlog_club *out);
int liftlog_@@ll_clubs_list(liftlog_client *c, «const char *token, const char *cursor, int64_t limit», liftlog_club *out, int64_t *count,
                            char *next);
int liftlog_@@ll_clubs_of(liftlog_client *c, «const char *token, int64_t athlete, const char *cursor, int64_t limit», liftlog_club *out,
                          int64_t *count, char *next);
int liftlog_@@ll_club_join(liftlog_client *c, «const char *token, int64_t club»);
int liftlog_@@ll_club_leave(liftlog_client *c, «const char *token, int64_t club»);
int liftlog_@@ll_club_members(liftlog_client *c, «const char *token, int64_t club, const char *cursor, int64_t limit»,
                              liftlog_member *out, int64_t *count, char *next);
/* role must hold LIFTLOG_SLUG_MAX + 1 bytes. */
int liftlog_@@ll_club_role(liftlog_client *c, «const char *token, int64_t club, int64_t athlete», char *role);
int liftlog_@@ll_club_set_role(liftlog_client *c, «const char *token, int64_t club, int64_t athlete, const char *role»);
int liftlog_@@ll_club_kick(liftlog_client *c, «const char *token, int64_t club, int64_t athlete»);
int liftlog_@@ll_club_invite(liftlog_client *c, «const char *token, int64_t club, int64_t athlete»);
int liftlog_@@ll_club_invites(liftlog_client *c, «const char *token, int64_t club, const char *cursor, int64_t limit», int64_t *out,
                              int64_t *count, char *next);
int liftlog_@@ll_club_rename(liftlog_client *c, «const char *token, int64_t club, const char *name»);
int liftlog_@@ll_club_transfer(liftlog_client *c, «const char *token, int64_t club, int64_t athlete»);

/* Comments. */
int liftlog_@@ll_comment_post(liftlog_client *c, «const char *token, const char *kind, int64_t target, const char *text», int64_t *id);
int liftlog_@@ll_comment_get(liftlog_client *c, «const char *token, int64_t comment», liftlog_comment *out);
int liftlog_@@ll_comment_edit(liftlog_client *c, «const char *token, int64_t comment, const char *text»);
int liftlog_@@ll_comment_delete(liftlog_client *c, «const char *token, int64_t comment»);
int liftlog_@@ll_comments_list(liftlog_client *c, «const char *token, const char *kind, int64_t target, const char *cursor, int64_t limit»,
                               liftlog_comment *out, int64_t *count, char *next);
int liftlog_@@ll_comments_by(liftlog_client *c, «const char *token, int64_t athlete, const char *cursor, int64_t limit»,
                             liftlog_comment *out, int64_t *count, char *next);
int liftlog_@@ll_comments_count(liftlog_client *c, «const char *token, const char *kind, int64_t target», int64_t *count);

/* Follows. */
int liftlog_@@ll_follow(liftlog_client *c, «const char *token, int64_t athlete»);
int liftlog_@@ll_unfollow(liftlog_client *c, «const char *token, int64_t athlete»);
int liftlog_@@ll_followers(liftlog_client *c, «const char *token, int64_t athlete, const char *cursor, int64_t limit», int64_t *out,
                           int64_t *count, char *next);
int liftlog_@@ll_following(liftlog_client *c, «const char *token, int64_t athlete, const char *cursor, int64_t limit», int64_t *out,
                           int64_t *count, char *next);
int liftlog_@@ll_follows(liftlog_client *c, «const char *token, int64_t follower, int64_t followee», bool *out);

/* Uploads. */
int liftlog_@@ll_upload_begin(liftlog_client *c, «const char *token, int64_t day, const char *title, const char *key», int64_t *id);
int liftlog_@@ll_upload_add(liftlog_client *c, «const char *token, int64_t upload, int64_t exercise, int64_t grams, int64_t reps»,
                            int64_t *lines);
int liftlog_@@ll_upload_commit(liftlog_client *c, «const char *token, int64_t upload», int64_t *workout);
int liftlog_@@ll_upload_abort(liftlog_client *c, «const char *token, int64_t upload»);
int liftlog_@@ll_upload_get(liftlog_client *c, «const char *token, int64_t upload», liftlog_upload *out);
int liftlog_@@ll_uploads_list(liftlog_client *c, «const char *token, const char *cursor, int64_t limit», liftlog_upload *out,
                              int64_t *count, char *next);

#endif
