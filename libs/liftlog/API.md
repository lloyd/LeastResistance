# liftlog

liftlog is the client for a workout-logging site. Athletes log workouts made
of sets (an exercise, a weight in grams and a number of reps), earn personal
records, join clubs, follow each other and comment. Days are integer day
numbers; there are no dates or clocks.

Everything goes through a client: `connect()` loads the site and returns one.
Every other call is a client method, counts as one call, and is saved before
it returns, whether it succeeds or fails.

## Sessions

@@ll_login gives a session token, an opaque string. Every function except
@@ll_register and @@ll_login takes a token and acts as the athlete it belongs
to, called *you* below. Tokens last until @@ll_logout or until the
session expires: a site may limit a session to a number of calls, after which
the next call with that token fails with `expired` and the token is gone; log
in again for a new one. Each call that names a live token counts against it.

## Rate limit

A site may limit how many *metered* calls run per window of ticks. The site
keeps a tick clock: every call advances it by one tick, except @@ll_wait.
Windows are consecutive runs of ticks of a fixed length. A metered call made
when the window already holds its quota of metered calls fails with
`rate_limited` and does not use up quota. Every function is metered except
@@ll_register, @@ll_login, @@ll_logout, @@ll_quota, @@ll_retry_after and
@@ll_wait.

To recover from `rate_limited`, call @@ll_retry_after: if it returns n > 0,
call @@ll_wait with n, then retry; the retried call lands in a fresh window.

## Names and values

- A *slug* is 1 to 24 characters from `a-z`, `0-9` and `_`: handles, exercise
  names, groups, club names and tags.
- A *word* is 1 to 32 characters from `A-Z`, `a-z`, `0-9`, `_`, `.`, `:` and
  `-`: passwords, display names, workout titles and keys.
- Comment text is 1 to 140 printable ASCII characters (space to `~`), not
  starting or ending with a space.
- A day is 0 to 100000. Weights are in grams, 0 to 1000000. Reps are 1 to
  1000. Ids are positive integers, unique across everything on the site; an
  id that names nothing fails with `not_found`.
- A key is an optional external id of a workout, a word, unique among one
  athlete's workouts; the empty string means none.

## Pages

Every list is read in pages: a list function takes `cursor` and `limit` and
returns a pair of the items and the next cursor. Start with the empty cursor;
pass each page's next cursor to get the following page; the next cursor is
empty after the last page. `limit` must be 1 to 50. A cursor is the letter
`c` followed by the number of items before the page, as in `c50`; anything
else that is not empty fails with `invalid`. A list that shrinks between
pages may skip items: cursors count positions, not items.

Batch reads (`..._get_many`, @@ll_sets_for_workouts) take a list of ids, 1 to
50 of them (1 to 20 for @@ll_sets_for_workouts), and return the items in
ascending id order, each once however often it was asked for. If any id names
nothing the call fails with `not_found`; if any names something you may not
see it fails with `denied`.

## Visibility

Profiles, exercises, clubs and memberships are public. An athlete may hide
their training: the workouts, sets, records and stats of a hidden athlete are
visible only to themselves and to athletes they follow. Reading them otherwise
fails with `denied`; lists that span many athletes (@@ll_feed,
@@ll_comments_by) leave them out. Comments on a workout or record are visible
when their target is.

## Errors and check order

Kinds: `invalid`, `not_found`, `conflict`, `denied`, `unauthorized`,
`expired`, `rate_limited`, `retryable` and `failed`. Messages are for people;
programs should branch on the kind only.

Every function checks in this order and fails with the first problem found:

1. the token: unknown or logged out is `unauthorized`; used up is `expired`;
2. the rate limit, for a metered function: `rate_limited`;
3. arguments, cursor and limit: any malformed is `invalid`;
4. every id, handle or name the arguments refer to: `not_found`;
5. permission: `denied`;
6. the function's own checks, in the order its description gives;
7. scripted trouble: `retryable` or `failed` (see Uploads).

## Personal records

A record is an athlete's best set of one exercise: at most one per athlete
and exercise. Whenever a set is created or updated (by @@ll_set_add,
@@ll_set_update, @@ll_workout_copy or @@ll_upload_commit), it becomes the
record if there is none yet (a new record with a new id), or replaces the
record's grams, reps, day and workout if it has more grams, or equal grams
and more reps. Records never go down: deleting or lightening sets, or moving
or deleting workouts, leaves them as they are. A record's day is its
workout's day when the set was saved.

## In each language

The functions below are written language-neutrally: `-> x` is the result,
"page of x" is a page, "ids" is a list of integer ids. Records (athletes,
workouts, sets and so on) carry the fields each section lists, under these
spellings:

- Python: `liftlog.connect()` returns the client; records are named tuples
  with the listed fields; a page is a tuple `(items, next)`; ids are a list
  of ints. Failures raise `liftlog.Invalid`, `liftlog.NotFound`,
  `liftlog.Conflict`, `liftlog.Denied`, `liftlog.Unauthorized`,
  `liftlog.Expired`, `liftlog.RateLimited`, `liftlog.Retryable` or
  `liftlog.Failed`, all subclasses of `liftlog.Error`. Functions without a
  result return None.
- JavaScript: `require("./liftlog").connect()`; records are plain objects
  with the listed fields; a page is an array `[items, next]`; ids are an
  array of numbers. Failures throw the classes of the same names, which
  extend `LibError` and carry the kind in `code` (`"not_found"`).
- Lua: `require("liftlog").connect()`; methods are called with `:`.
  Records are tables with the listed fields; a page is a table
  `{ items, next }` indexed positionally (`page[1]`, `page[2]`); ids are a
  sequence of integers. A call returns its result (`true` for functions
  without one), or `nil` and a message that starts with the kind and a
  colon, as in `"not_found: no workout 7"`.
- Go: `liftlog.Connect()` returns `*liftlog.Client`; records are structs
  with capitalised fields (`ID`, `Athlete`, `Grams`); a page is
  `liftlog.Page[T]{Items, Next}`; ids are `[]int64`. Every method returns
  its result and an `error`; test the kind with `errors.Is(err,
  liftlog.ErrNotFound)` (also `ErrInvalid`, `ErrConflict`, `ErrDenied`,
  `ErrUnauthorized`, `ErrExpired`, `ErrRateLimited`, `ErrRetryable`,
  `ErrFailed`).
- Rust: `liftlog::connect()` returns `liftlog::Client`; methods take
  `&mut self` and `&str` for strings, `&[i64]` for ids; records are structs;
  a page is `Page<T> = (Vec<T>, String)`. Every method returns
  `Result<T, liftlog::Error>`, whose variants `Invalid`, `NotFound`,
  `Conflict`, `Denied`, `Unauthorized`, `Expired`, `RateLimited`,
  `Retryable` and `Failed` each hold a message.
- C++: `liftlog::connect()` returns `liftlog::Client`; strings are
  `std::string`, ids `std::vector<std::int64_t>`; a page is
  `liftlog::Page<T> = std::pair<std::vector<T>, std::string>`. Failures
  throw `liftlog::Invalid`, `liftlog::NotFound` and so on, all derived from
  `liftlog::Error` (a `std::runtime_error`).
- C: `liftlog_connect()` returns a `liftlog_client *` (free it with
  `liftlog_disconnect`). Every function is `liftlog_NAME(client, inputs...,
  outputs...)` and returns a status: `LIFTLOG_OK` (0) or one of
  `LIFTLOG_INVALID`, `LIFTLOG_NOT_FOUND`, `LIFTLOG_CONFLICT`,
  `LIFTLOG_DENIED`, `LIFTLOG_UNAUTHORIZED`, `LIFTLOG_EXPIRED`,
  `LIFTLOG_RATE_LIMITED`, `LIFTLOG_RETRYABLE`, `LIFTLOG_FAILED`. Records are
  structs (`liftlog_athlete`, `liftlog_workout`, ...) with fixed-size
  strings; `liftlog.h` gives every size limit. A list of ids is passed as
  `const int64_t *ids, int64_t n`. Results go to out-parameters: one record
  or number through a pointer; a token into a buffer of
  `LIFTLOG_TOKEN_MAX + 1` chars; a batch read into an array plus
  `int64_t *count`; a page into an array of at least `limit` items, plus
  `int64_t *count` and a `next` buffer of `LIFTLOG_CURSOR_MAX + 1` chars,
  which must not be the cursor argument itself. Outputs are only written
  on `LIFTLOG_OK`.

## Functions

### Sessions and the site

#### @@ll_register(«handle, password, name») -> id

Creates an athlete with a slug handle, a word password and a word display
name, visible to all. Fails with `conflict` if the handle is taken.

#### @@ll_login(«handle, password») -> token

A new session. Fails with `denied` for an unknown handle or a wrong password.

#### @@ll_logout(«token»)

Ends the session.

#### @@ll_whoami(«token») -> id

Your athlete id.

#### @@ll_today(«token») -> day

The site's current day.

#### @@ll_quota(«token») -> count

How many more metered calls the current window allows, or -1 if the site has
no rate limit.

#### @@ll_retry_after(«token») -> ticks

0 if a metered call made next would not be limited; else how many ticks to
pass to @@ll_wait so the next call starts a fresh window.

#### @@ll_wait(«token, ticks»)

Lets `ticks` ticks pass, 1 to 10000, this call's own tick among them.

### Athletes

An athlete is `id`, `handle`, `name` and `hidden` (a boolean).

#### @@ll_athlete_get(«token, athlete») -> athlete

#### @@ll_athlete_find(«token, handle») -> athlete

#### @@ll_athletes_get_many(«token, ids») -> athletes

#### @@ll_athletes_list(«token, cursor, limit») -> page of athletes

By id.

#### @@ll_athletes_search(«token, prefix, cursor, limit») -> page of athletes

Athletes whose handle starts with `prefix`, by handle. The prefix is empty or
a slug.

#### @@ll_athlete_rename(«token, name»)

Sets your display name.

#### @@ll_athlete_set_hidden(«token, hidden»)

Hides or shows your training.

#### @@ll_athlete_stats(«token, athlete») -> stats

`workouts`, `sets`, `volume` (the sum of grams times reps over all sets) and
`records`.

### Exercises

An exercise is `id`, `name` (a slug, unique) and `group` (a slug).

#### @@ll_exercise_get(«token, exercise») -> exercise

#### @@ll_exercise_find(«token, name») -> exercise

#### @@ll_exercises_get_many(«token, ids») -> exercises

#### @@ll_exercises_list(«token, cursor, limit») -> page of exercises

By id.

#### @@ll_exercises_in_group(«token, group, cursor, limit») -> page of exercises

By name.

#### @@ll_exercise_create(«token, name, group») -> id

Fails with `conflict` if the name is taken.

### Workouts

A workout is `id`, `athlete`, `day`, `title` (a word), `key` (empty if none)
and `sets` (how many it holds, at most 50). Only its athlete may change it.

#### @@ll_workout_create(«token, day, title») -> id

An empty workout of yours, without a key.

#### @@ll_workout_get(«token, workout») -> workout

#### @@ll_workout_find(«token, athlete, key») -> workout

The athlete's workout with this key (a word). Fails with `not_found` if none.

#### @@ll_workouts_get_many(«token, ids») -> workouts

#### @@ll_workouts_list(«token, athlete, first, last, cursor, limit») -> page of workouts

The athlete's workouts on days `first` to `last` inclusive, by day, then id.
Fails with `invalid` if `first` is after `last`.

#### @@ll_feed(«token, cursor, limit») -> page of workouts

Workouts of the athletes you follow, latest day first, then highest id first.

#### @@ll_workout_rename(«token, workout, title»)

#### @@ll_workout_move(«token, workout, day»)

#### @@ll_workout_delete(«token, workout»)

Deletes the workout with its sets, tags and comments.

#### @@ll_workout_copy(«token, workout, day») -> id

A new workout of yours on `day` with the same title, no key, and a copy of
each set of a workout you can see, in order. New ids go to the workout, then
to each set in turn, each followed by a new record's id if it makes one.

#### @@ll_workout_tag(«token, workout, tag»)

Fails with `conflict` if the workout has the tag or already has 8 tags.

#### @@ll_workout_untag(«token, workout, tag»)

Fails with `not_found` if the workout lacks the tag.

#### @@ll_workout_tags(«token, workout») -> tags

The workout's tags in ascending order.

#### @@ll_workouts_tagged(«token, athlete, tag, cursor, limit») -> page of workouts

The athlete's workouts with the tag, by id.

### Sets

A set is `id`, `workout`, `exercise`, `grams` and `reps`. Only the workout's
athlete may change it.

#### @@ll_set_add(«token, workout, exercise, grams, reps») -> id

Adds a set to the workout; a new record, if any, takes the next id. Fails
with `conflict` if the workout has 50 sets.

#### @@ll_set_get(«token, set») -> set

#### @@ll_set_update(«token, set, grams, reps»)

#### @@ll_set_delete(«token, set»)

#### @@ll_sets_list(«token, workout, cursor, limit») -> page of sets

By id.

#### @@ll_sets_for_workouts(«token, ids») -> sets

Every set of up to 20 workouts, by workout id, then set id.

#### @@ll_sets_by_exercise(«token, athlete, exercise, cursor, limit») -> page of sets

The athlete's sets of the exercise, by id.

### Personal records

A record is `id`, `athlete`, `exercise`, `grams`, `reps`, `day` and
`workout`.

#### @@ll_record_get(«token, record») -> record

#### @@ll_record_find(«token, athlete, exercise») -> record

Fails with `not_found` if the athlete has no record for the exercise.

#### @@ll_records_get_many(«token, ids») -> records

#### @@ll_records_list(«token, athlete, cursor, limit») -> page of records

By exercise id.

#### @@ll_records_since(«token, athlete, day, cursor, limit») -> page of records

The athlete's records whose day is `day` or later, by exercise id.

### Clubs

A club is `id`, `name` (a slug, unique), `owner`, `open` (a boolean: anyone
may join) and `members` (a count). A member is `athlete`, `role` (`owner`,
`admin` or `member`) and `since` (the day they joined). A club has exactly
one owner.

#### @@ll_club_create(«token, name, open») -> id

You become its owner. Fails with `conflict` if the name is taken.

#### @@ll_club_get(«token, club») -> club

#### @@ll_club_find(«token, name») -> club

#### @@ll_clubs_list(«token, cursor, limit») -> page of clubs

By id.

#### @@ll_clubs_of(«token, athlete, cursor, limit») -> page of clubs

The clubs the athlete belongs to, by id.

#### @@ll_club_join(«token, club»)

You may join an open club or one that invited you (the invitation is used
up); otherwise `denied`. Fails with `conflict` if you are a member.

#### @@ll_club_leave(«token, club»)

Fails with `not_found` if you are not a member, then `conflict` if you are
the owner.

#### @@ll_club_members(«token, club, cursor, limit») -> page of members

By athlete id.

#### @@ll_club_role(«token, club, athlete») -> role

Fails with `not_found` if the athlete is not a member.

#### @@ll_club_set_role(«token, club, athlete, role»)

Makes a member `admin` or `member` (any other role is `invalid`). Fails with
`not_found` if the athlete is not a member, `denied` unless you own the club,
and `conflict` for the owner.

#### @@ll_club_kick(«token, club, athlete»)

Removes a member. Fails with `not_found` if the athlete is not a member;
`denied` unless you are the owner, or an admin removing a plain member;
`conflict` for the owner.

#### @@ll_club_invite(«token, club, athlete»)

Fails with `denied` unless you are the owner or an admin, then `conflict` if
the athlete is a member or already invited.

#### @@ll_club_invites(«token, club, cursor, limit») -> page of athlete ids

Pending invitations, ascending. Only for the owner and admins.

#### @@ll_club_rename(«token, club, name»)

Owner only. Fails with `conflict` if any club has the name.

#### @@ll_club_transfer(«token, club, athlete»)

Makes a member the owner; you stay on as an admin. Fails with `not_found` if
the athlete is not a member, `denied` unless you own the club, and `conflict`
if the athlete is you.

### Comments

A comment is `id`, `author`, `kind` (`workout`, `record` or `club`),
`target` (the id of the workout, record or club), `day` (the site's day when
posted) and `text`.

#### @@ll_comment_post(«token, kind, target, text») -> id

On a workout or record you can see, or on a club you belong to (else
`denied`).

#### @@ll_comment_get(«token, comment») -> comment

#### @@ll_comment_edit(«token, comment, text»)

Author only.

#### @@ll_comment_delete(«token, comment»)

By its author, the athlete owning the workout or record, or an owner or
admin of the club.

#### @@ll_comments_list(«token, kind, target, cursor, limit») -> page of comments

Comments on one target, by id.

#### @@ll_comments_by(«token, athlete, cursor, limit») -> page of comments

The athlete's comments you can see, by id.

#### @@ll_comments_count(«token, kind, target») -> count

### Follows

#### @@ll_follow(«token, athlete»)

Fails with `conflict` if the athlete is you or you already follow them.

#### @@ll_unfollow(«token, athlete»)

Fails with `not_found` if you do not follow them.

#### @@ll_followers(«token, athlete, cursor, limit») -> page of athlete ids

Who follows the athlete, ascending.

#### @@ll_following(«token, athlete, cursor, limit») -> page of athlete ids

Whom the athlete follows, ascending.

#### @@ll_follows(«token, follower, followee») -> boolean

### Uploads

An upload builds a workout in steps: begin it, add its sets as lines, then
commit it, which creates the workout and its sets at once. An upload is
`id`, `day`, `title`, `key`, `state` (`open`, `committed` or `failed`),
`workout` (the committed workout's id, else 0) and `lines` (how many lines
are waiting). Uploads are private: another athlete's upload is `denied`.

The site is flaky. A call to @@ll_upload_begin, @@ll_upload_add,
@@ll_upload_commit or @@ll_comment_post that passes every other check may
fail with `retryable`, in one of two ways that look the same: either nothing
happened, or the call took effect and only its answer was lost. Retrying a
lost call repeats it, so check before retrying anything but a commit, which
is safe to retry (an upload that is no longer open fails with `conflict`). A
call to @@ll_upload_add or @@ll_upload_commit may instead fail with `failed`:
the upload is now `failed`, can only be aborted, and keeps its key until it
is.

#### @@ll_upload_begin(«token, day, title, key») -> id

An open upload of a workout of yours. Fails with `conflict` if the key is not
empty and one of your workouts, or one of your uploads that is not
committed, has it.

#### @@ll_upload_add(«token, upload, exercise, grams, reps») -> lines

Adds a line; returns how many lines the upload now has. Fails with
`conflict` unless the upload is open, then `conflict` if it has 50 lines.

#### @@ll_upload_commit(«token, upload») -> workout id

Creates the workout, with the upload's key, and its sets in line order; the
upload becomes `committed` with no lines waiting. New ids go to the workout,
then to each set in turn, each followed by a new record's id if it makes
one. Fails with `conflict` unless the upload is open, then `conflict` if it
has no lines.

#### @@ll_upload_abort(«token, upload»)

Deletes an open or failed upload. Fails with `conflict` if it is committed.

#### @@ll_upload_get(«token, upload») -> upload

#### @@ll_uploads_list(«token, cursor, limit») -> page of uploads

Your uploads, by id.
