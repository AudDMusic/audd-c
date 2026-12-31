# audd-c

[![Powered by AudD](https://img.shields.io/badge/Music_Recognition-AudD_API-2a4eef)](https://audd.io)
[![CI](https://github.com/AudDMusic/audd-c/actions/workflows/ci.yml/badge.svg)](https://github.com/AudDMusic/audd-c/actions/workflows/ci.yml)

Official C SDK for [music recognition API](https://audd.io): identify music from a short audio clip, a long audio file, or a live stream.

The API itself is so simple that it can easily be used even without an SDK: [docs.audd.io](https://docs.audd.io).

## Hello, AudD

Build with CMake (3.16+) and link against `audd`. Requires libcurl
development headers on your system; everything else (cJSON for JSON,
optional Unity for tests) is vendored under `vendor/`.

```sh
# Debian / Ubuntu
sudo apt-get install libcurl4-openssl-dev cmake

# macOS (libcurl is there already)
brew install cmake

# Windows
vcpkg install curl
```

Drop the SDK into your CMake project via `FetchContent`:

```cmake
include(FetchContent)
FetchContent_Declare(audd
    GIT_REPOSITORY https://github.com/AudDMusic/audd-c.git
    GIT_TAG        v1.6.0
)
FetchContent_MakeAvailable(audd)

target_link_libraries(your_app PRIVATE audd)
```

On Windows, pass vcpkg's toolchain file to CMake, so that it finds libcurl: `-DCMAKE_TOOLCHAIN_FILE=C:/path/to/vcpkg/scripts/buildsystems/vcpkg.cmake`.

Or build & install system-wide:

```sh
git clone https://github.com/AudDMusic/audd-c
cmake -S audd-c -B audd-c/build -DCMAKE_BUILD_TYPE=Release
cmake --build audd-c/build -j
sudo cmake --install audd-c/build
```

Get your API token at [dashboard.audd.io](https://dashboard.audd.io). The first 300 requests are free.

Identify a song hosted at a URL:

```c
#include <audd.h>
#include <stdio.h>

int main(void) {
    audd_client_t *client = audd_client_new("your-api-token", NULL);

    audd_recognition_t *r = NULL;
    audd_error_t e = audd_recognize(client,
        "https://audd.tech/example.mp3", NULL, &r);

    if (e != AUDD_OK) {
        fprintf(stderr, "%s\n", audd_last_error_message(client));
    } else if (r == NULL) {
        printf("no match\n");
    } else {
        printf("%s — %s\n",
               audd_recognition_get_artist(r),
               audd_recognition_get_title(r));
        audd_recognition_free(r);
    }
    audd_client_free(client);
    return 0;
}
```

Identify a song from a local file path — same call, the SDK auto-detects
URLs vs. paths:

```c
audd_recognize(client, "/path/to/clip.mp3", NULL, &r);
```

For longer audio files, use `audd_recognize_enterprise`,
which returns multiple matches across the file's chunks. Each match
carries the same core tags plus `score`, `start_seconds`, `end_seconds`,
`start_offset`, `end_offset`, `isrc`, `upc`. Access to `isrc`, `upc`, and
`score` requires a Startup plan or higher — [contact us](mailto:api@audd.io)
for enterprise features. A match from your [custom catalog](#custom-catalog-advanced)
carries `audio_id` instead of artist/title: check
`audd_enterprise_match_is_custom_match(m)` and read
`audd_enterprise_match_get_audio_id(m)`.

`start_seconds` and `end_seconds` tell you where the match plays in your
file, in seconds; they are `-1.0` when unknown. They are precise because the
SDK requests accurate offsets by default (set `opts.accurate_offsets = 0` to
opt out). `start_offset` and `end_offset` are the raw fragment-relative
milliseconds behind them.

```c
audd_enterprise_options_t opts = audd_enterprise_options_default();
opts.limit = 1; /* recognize at most one 12-second chunk while you try it out */

audd_enterprise_result_t *r = NULL;
audd_recognize_enterprise(client, "/long/file.mp3", &opts, &r);

for (size_t i = 0; i < audd_enterprise_result_count(r); ++i) {
    const audd_enterprise_match_t *m = audd_enterprise_result_at(r, i);
    printf("[%d] %s — %s  (%.1fs-%.1fs)\n",
           audd_enterprise_match_get_score(m),
           audd_enterprise_match_get_artist(m),
           audd_enterprise_match_get_title(m),
           audd_enterprise_match_get_start_seconds(m),
           audd_enterprise_match_get_end_seconds(m));
}
audd_enterprise_result_free(r);
```

Requires a C99 compiler on Linux, macOS or Windows.

All texts are UTF-8, also the paths of files. On Windows, call `SetConsoleOutputCP(CP_UTF8)` from `windows.h` before you print them to the console.

## Authentication

Pass your token to `audd_client_new`:

```c
audd_client_t *client = audd_client_new("your-api-token", NULL);
```

Or pass `NULL` and the SDK reads the `AUDD_API_TOKEN` environment variable:

```c
/* AUDD_API_TOKEN=your-token … */
audd_client_t *client = audd_client_new(NULL, NULL);
```

Get a real token at [dashboard.audd.io](https://dashboard.audd.io). The
public `"test"` token works for the snippets above but is capped at
10 requests/day.

For long-running services that pull tokens from a secret manager and
need to swap them without restarting:

```c
audd_client_set_api_token(client, new_token); /* thread-safe */
```

Safe to call while requests are in flight on other threads: each request
snapshots the token before use, so in-flight requests finish with whichever
token was current when they started; subsequent ones use the new value.

If you'd rather fail fast at construction time when no token is
configured, use `audd_client_new_strict`, which writes
`AUDD_ERR_AUTHENTICATION` to its `audd_error_t *` out-param and returns
`NULL`.

## What you get back

By default `audd_recognize` returns the core tags plus AudD's universal
song link — no metadata-block opt-in needed:

```c
audd_recognition_t *r = NULL;
audd_recognize(client, "https://audd.tech/example.mp3", NULL, &r);

/* Any getter may return NULL when the field is absent; guard before %s. */
#define OR_NONE(x) ((x) ? (x) : "(none)")

printf("%s — %s\n",
       OR_NONE(audd_recognition_get_artist(r)),
       OR_NONE(audd_recognition_get_title(r)));
printf("Album:    %s\n", OR_NONE(audd_recognition_get_album(r)));
printf("Released: %s\n", OR_NONE(audd_recognition_get_release_date(r)));
printf("Label:    %s\n", OR_NONE(audd_recognition_get_label(r)));
printf("AudD:     %s\n", OR_NONE(audd_recognition_get_song_link(r)));

/* Helpers, driven off song_link — work without any return-metadata opt-in: */
printf("Cover:    %s\n", OR_NONE(audd_recognition_thumbnail_url(r)));
printf("Spotify:  %s\n", OR_NONE(audd_recognition_streaming_url(r, AUDD_PROVIDER_SPOTIFY)));

audd_recognition_free(r);
```

If you need provider-specific metadata blocks, opt in per call. Request
only what you need — each provider you ask for adds latency:

```c
const char *want[] = { "apple_music", "spotify", NULL };
audd_recognize_options_t opts = { .return_metadata = want };

audd_recognition_t *r = NULL;
audd_recognize(client, "https://audd.tech/example.mp3", &opts, &r);

const audd_apple_music_t *am = audd_recognition_apple_music(r);
const audd_spotify_t     *sp = audd_recognition_spotify(r);
if (am) printf("Apple Music: %s\n", OR_NONE(audd_apple_music_get_url(am)));
if (sp) printf("Spotify URI: %s\n", OR_NONE(audd_spotify_get_uri(sp)));
printf("Preview:     %s\n", OR_NONE(audd_recognition_preview_url(r)));
```

Valid `return_metadata` values: `apple_music`, `spotify`, `deezer`,
`musicbrainz`. Each metadata-block accessor returns `NULL`
when the corresponding block wasn't requested or wasn't returned.

### Reading additional metadata

Recognition results, enterprise and stream-callback matches, and the Apple
Music, Spotify and Deezer blocks have typed accessors plus a generic
`*_extra(obj, "key")` escape hatch that returns the field's unparsed JSON.
Use it to read fields outside the typed surface:

```c
const char *song_length_json = audd_recognition_extra(r, "song_length");
/* song_length_json is e.g. "120" — parse with whatever JSON tool you like. */

const audd_apple_music_t *am = audd_recognition_apple_music(r);
const char *genres_json = audd_apple_music_extra(am, "genreNames");
/* "[\"Pop\",\"Rock\"]" — caller-driven parsing keeps the SDK lean. */
```

`audd_recognition_raw_response(r)` returns the full unparsed JSON of the
result block when you'd rather walk it yourself.

For sending arbitrary form fields the typed parameters don't cover, pass an
`extra_parameters` NULL-terminated array (alternating keys and values) via the
options struct:

```c
const char *extras[] = { "my_custom_flag", "1", NULL };
audd_recognize_options_t opts = {0};
opts.return_metadata = (const char *[]){ "apple_music", NULL };
opts.extra_parameters = extras;
audd_recognize(client, source, &opts, &r);
```

Typed parameters win on collision.

## Errors

Every fallible call returns an `audd_error_t` enum. Match by category:

```c
audd_error_t e = audd_recognize(client, source, NULL, &r);
switch (e) {
case AUDD_OK: break;
case AUDD_ERR_AUTHENTICATION: /* 900 / 901 / 903 — token problems */ break;
case AUDD_ERR_QUOTA:          /* 902 — quota exceeded */            break;
case AUDD_ERR_INVALID_AUDIO:  /* 300 / 400 / 500 — audio is bad */   break;
case AUDD_ERR_RATE_LIMIT:     /* 611 / 613 / 614 — back off and retry */ break;
case AUDD_ERR_SERVER:         /* 5xx, non-JSON gateway */            break;
default:
    fprintf(stderr, "audd: %s — %s\n",
            audd_error_string(e), audd_last_error_message(client));
}
```

For the underlying numeric AudD code (e.g. 901, 904) and the X-Request-Id
of the response, use the per-client accessors:

```c
int code = audd_last_error_code(client);
const char *msg = audd_last_error_message(client);
const char *rid = audd_last_request_id(client);
```

Sentinels: `AUDD_ERR_AUTHENTICATION`, `AUDD_ERR_QUOTA`,
`AUDD_ERR_SUBSCRIPTION`, `AUDD_ERR_CUSTOM_CATALOG_ACCESS`,
`AUDD_ERR_INVALID_REQUEST`, `AUDD_ERR_INVALID_AUDIO`,
`AUDD_ERR_RATE_LIMIT`, `AUDD_ERR_STREAM_LIMIT`,
`AUDD_ERR_NOT_RELEASED`, `AUDD_ERR_BLOCKED`, `AUDD_ERR_NEEDS_UPDATE`,
`AUDD_ERR_SERVER`, `AUDD_ERR_CONNECTION`, `AUDD_ERR_SERIALIZATION`,
`AUDD_ERR_INVALID_ARGUMENT`, `AUDD_ERR_OUT_OF_MEMORY`, `AUDD_ERR_IO`,
`AUDD_ERR_CLOSED`, `AUDD_ERR_NOT_FOUND`.

`audd_streams_add` returns `AUDD_ERR_STREAM_LIMIT` when the account is at
its stream limit (the API answers 610, or 902 for this call); elsewhere 902
is `AUDD_ERR_QUOTA`.

## Configuration

```c
audd_options_t opts = audd_options_default();
opts.standard_timeout_seconds   = 60;
opts.enterprise_timeout_seconds = 7200;
opts.max_attempts               = 5;
opts.backoff_ms                 = 1000;
opts.user_agent_suffix          = "myapp/1.0";
opts.ca_bundle_path             = "/etc/ssl/certs/ca-bundle.crt";

audd_client_t *client = audd_client_new("your-api-token", &opts);
```

Retries are cost-aware:

- Read endpoints retry on 408/429/5xx and any net error.
- Recognition endpoints retry only on 5xx and pre-upload connection
  failures (DNS, TCP dial). Each retry sends the audio again: with
  `opts.max_attempts = 1`, every call is sent once. After a timeout, or when
  the connection breaks after the upload, a recognition isn't sent again,
  because the server may already have the audio.
- Mutating endpoints retry only on pre-upload connection failures.
- Custom-catalog uploads are never retried automatically (see
  [Custom catalog](#custom-catalog-advanced)).

A request that uses a deprecated parameter is answered as before, and the SDK
writes the API's message about it to stderr. To receive the message instead,
call `audd_client_set_on_deprecation(client, fn, user_data)` before the first
request.

### Plugging in a custom allocator

Embedded targets, profilers, or sandboxes can replace the SDK's allocator
once at process start, before any other `audd_*` call:

```c
audd_allocator_t alloc = {
    .malloc_fn  = my_arena_malloc,
    .free_fn    = my_arena_free,
    .realloc_fn = my_arena_realloc,
};
audd_set_allocator(&alloc);
```

Pass `NULL` to restore the libc defaults. The same hooks also serve the
bundled cJSON parser; libcurl keeps its own allocator.

## Streams

Stream recognition turns AudD into a continuous monitor for an audio
stream (internet radio, Twitch, YouTube live, raw HLS/Icecast) and
notifies you for every recognized song. Set up streams once, then receive
matches via a callback URL, longpoll for them, or
[read the plays later](#past-plays-and-airplay-reports).

```c
/* 1. Tell AudD where to POST recognition results for your account. */
const char *want[] = { "apple_music", "spotify", NULL };
audd_streams_set_callback_url_options_t opts = { want };
audd_error_t e = audd_streams_set_callback_url(client, "https://your.app/audd/callback", &opts);

/* 2. Add streams to monitor. */
audd_add_stream_request_t r1 = { "https://example.com/radio.m3u8", 1, NULL };
audd_add_stream_request_t r2 = { "twitch:somechannel", 2, NULL };
if (e == AUDD_OK) e = audd_streams_add(client, &r1);
if (e == AUDD_OK) e = audd_streams_add(client, &r2);

/* 3. Inspect what you have configured. */
audd_stream_list_t *list = NULL;
if (e == AUDD_OK) e = audd_streams_list(client, &list);
if (e != AUDD_OK) fprintf(stderr, "%s\n", audd_last_error_message(client));
for (size_t i = 0; i < audd_stream_list_count(list); ++i) {
    const audd_stream_t *s = audd_stream_list_at(list, i);
    printf("%d %s running=%d\n",
           audd_stream_get_radio_id(s),
           audd_stream_get_url(s),
           audd_stream_get_running(s));
}
audd_stream_list_free(list);
```

Inside your callback receiver — whatever HTTP framework you've embedded
(libmicrohttpd, mongoose, civetweb, your own server) — read the POST
body bytes and parse them with `audd_parse_callback`:

```c
#define OR_NONE(x) ((x) ? (x) : "(none)")

/* Call this with the body of each POST, then answer 200 OK. */
static void on_callback(const void *body, size_t body_len)
{
    audd_stream_callback_match_t *match = NULL;
    audd_stream_callback_notification_t *notif = NULL;
    char *err = NULL;
    audd_parse_callback(body, body_len, &match, &notif, &err);
    if (match != NULL) {
        const audd_stream_callback_song_t *s = audd_stream_callback_match_get_song(match);
        printf("%s — %s\n", OR_NONE(audd_stream_callback_song_get_artist(s)),
               OR_NONE(audd_stream_callback_song_get_title(s)));
    } else if (notif != NULL) {
        printf("notification: %s\n",
               OR_NONE(audd_stream_callback_notification_get_message(notif)));
    } else {
        printf("%s\n", OR_NONE(err)); /* not a callback */
    }
    audd_stream_callback_match_free(match);
    audd_stream_callback_notification_free(notif);
    audd_string_free(err);
}
```

Answer `200 OK` to every POST on the callback path, and log a body you can't
read: a callback that gets another status is
[put in a queue and sent again](https://docs.audd.io/streams#using-callbacks).

A match is one play of a song. `audd_stream_callback_match_get_song` is the
top match; the alternatives (`audd_stream_callback_match_get_alternative`) can
have other candidates for the same play, sometimes with a different artist or
title.

See [`examples/streams_callback_handler.c`](examples/streams_callback_handler.c)
and [`examples/streams_setup.c`](examples/streams_setup.c) for runnable code.

### Receiving events without a callback URL (longpoll)

If hosting a callback receiver isn't an option, longpoll for events
from the client side. The consumer runs on the calling thread and reports
through callbacks; a handle you create lets another thread or a signal
handler stop it:

```c
static audd_longpoll_t *lp;

static void on_sigint(int sig) { audd_longpoll_close(lp); } /* signal-safe */

/* … */
int radio_id = 1; /* any integer you choose — your handle for this stream */

lp = audd_longpoll_new();
audd_longpoll_callbacks_t cb = {
    .on_match        = on_match,
    .on_notification = on_notification,
    .on_error        = on_error,
    .user_data       = my_state,
};
signal(SIGINT, on_sigint);
audd_error_t e = audd_longpoll_run_by_radio_id_with_handle(lp, client, radio_id,
                                                           NULL, &cb);
/* Blocks. AUDD_OK after audd_longpoll_close; otherwise the error that
   on_error received. */
signal(SIGINT, SIG_DFL);
audd_longpoll_free(lp);
```

Events arrive in order, and each poll asks only for events newer than the
last one. Network failures and HTTP 408, 429 and 5xx responses are retried
after a pause that grows from 1 to 30 seconds, up to 8 in a row;
`audd_longpoll_set_on_retry(lp, fn)` reports each one. The next failure, or
a request the server rejects (for example a `timeout` outside 1–120
seconds), ends the run through `on_error`, which fires once.
`audd_longpoll_close` also interrupts a waiting request, within about a
second.

Longpoll delivers events only when the account has a callback URL
configured; if you have no receiver, set `https://audd.tech/empty/`, which
discards the POSTs. The run checks this first and ends with
`AUDD_ERR_INVALID_REQUEST` when none is set (`opts.skip_callback_check = 1`
skips the check).

`audd_derive_longpoll_category(token, radio_id, out)` computes a stream's
category on a server, so you can ship it to a consumer that never holds the
api_token. That consumer builds a client without a token and passes the
category to `audd_longpoll_run_with_handle(lp, consumer, category, NULL, &cb)`;
longpoll requests carry no token.

### Past plays and airplay reports

AudD stores the plays of your streams for 13 months, so you can also read
them later, without a server of your own. `audd_streams_plays` goes through
all the plays in a time range, and calls your function for each one:

```c
#define OR_NONE(x) ((x) ? (x) : "(none)")

static int on_play(const audd_stream_play_t *play, void *user_data)
{
    const audd_stream_callback_match_t *match = audd_stream_play_get_match(play);
    const audd_stream_callback_song_t *song = audd_stream_callback_match_get_song(match);
    printf("%s %s — %s\n", OR_NONE(audd_stream_callback_match_get_timestamp(match)),
           OR_NONE(audd_stream_callback_song_get_artist(song)),
           OR_NONE(audd_stream_callback_song_get_title(song)));
    return 0; /* go on; another value stops */
}

/* … */
const int radio_id = 42;
const int64_t start = 1797724800; /* December 20, 2026, 00:00 UTC */
const int64_t end = start + 7 * 24 * 60 * 60;

audd_streams_plays_options_t opts = {
    .radio_ids = &radio_id, .radio_id_count = 1,
    .from_time = start, .to_time = end,
};
audd_error_t e = audd_streams_plays(client, &opts, on_play, NULL);
if (e != AUDD_OK) fprintf(stderr, "%s\n", audd_last_error_message(client));
```

`audd_stream_play_get_match` returns everything that a match from a callback
has. A play also has an ID (`audd_stream_play_get_play_id`) and a start time
(`audd_stream_play_get_start_time`). Leave out the `radio_ids` to get the
plays of all your streams, or pass an array of IDs. Without times, you get the
last 24 hours. `audd_streams_plays_page` returns a single page with the cursor
of the next one, for example for a web page with a "Next" button.

Times are in seconds since 1970 (UTC), like those from `time()`. To make one
from a date, use `timegm` (on Windows, `_mkgmtime`): `mktime` reads the date
as local time.

`audd_streams_report` counts the plays of each song:

```c
audd_streams_report_options_t report_opts = {
    .from_time = start, .to_time = end,
    .group_by = "song",
};
audd_stream_report_t *report = NULL;
e = audd_streams_report(client, &report_opts, &report);
if (e != AUDD_OK) fprintf(stderr, "%s\n", audd_last_error_message(client));
for (size_t i = 0; i < audd_stream_report_count(report); ++i) {
    const audd_stream_report_row_t *row = audd_stream_report_at(report, i);
    printf("%d %s — %s\n",
           audd_stream_report_row_get_plays(row),
           audd_stream_report_row_get_artist(row),
           audd_stream_report_row_get_title(row));
}
audd_stream_report_free(report);
```

Without `.group_by`, there's a row for each stream, song and day. The days are
in UTC, or in the time zone that you set as `.timezone`, for example
`Europe/Berlin`. If you set one, let the report begin and end at midnight
there, too: otherwise, the first and the last day aren't complete.

`audd_streams_report_file` gets the same report as a CSV or Excel file:

```c
audd_stream_report_file_t *file = NULL;
e = audd_streams_report_file(client, &report_opts, "xlsx", &file);
if (e == AUDD_OK) {
    FILE *out = fopen(audd_stream_report_file_get_filename(file), "wb");
    if (out != NULL) {
        fwrite(audd_stream_report_file_get_data(file), 1,
               audd_stream_report_file_get_size(file), out);
        fclose(out);
    }
} else {
    fprintf(stderr, "%s\n", audd_last_error_message(client));
}
audd_stream_report_file_free(file);
```

A report can cover up to 93 days, and `audd_streams_plays` any number of days.
The first stored plays are from December 19, 2026, and plays are stored only
while your account has a callback URL (`https://audd.tech/empty/` is enough).
The [docs](https://docs.audd.io/streams#past-plays-and-airplay-reports) have
all the fields.

## Custom catalog (advanced)

> [!WARNING]
> The custom-catalog endpoint is **not** music recognition. It adds songs
> to your account's **private fingerprint database**, so AudD's
> recognition can later identify *your own* tracks for *your account
> only*. If you intended to identify music, use `audd_recognize` (or
> `audd_recognize_enterprise` for longer audio files) instead.

```c
audd_custom_catalog_add(client, /*audio_id=*/42, "/path/to/track.mp3");
audd_custom_catalog_add(client, /*audio_id=*/43, "https://example.com/track.mp3");

audd_catalog_song_list_t *songs = NULL;
if (audd_custom_catalog_list(client, &songs) == AUDD_OK) {
    for (size_t i = 0; i < audd_catalog_song_list_count(songs); ++i) {
        printf("%lld\n", (long long)audd_catalog_song_get_audio_id(audd_catalog_song_list_at(songs, i)));
    }
    audd_catalog_song_list_free(songs);
}

audd_custom_catalog_delete(client, /*audio_id=*/42);
```

The formats and the limits are in the [documentation](https://docs.audd.io/upload_audio_endpoint).

The upload is sent once and never retried automatically: check the error
before sending it again (an upload to an `audio_id` that already holds a
song replaces it).

An `audio_id` that doesn't fit into an `int` works, too: with
`audd_custom_catalog_add64` and `audd_custom_catalog_add_bytes64`, and in a
match with `audd_recognition_get_audio_id64` and
`audd_enterprise_match_get_audio_id64`.

Custom-catalog access requires a separate subscription. Contact
api@audd.io to get it enabled. With this access, `audd_recognize` searches
your songs instead of our music database.

## Advanced

`audd_advanced_raw_request` is a generic escape hatch for AudD endpoints
not yet wrapped by this SDK:

```c
const char *params[] = { "param", "value", NULL };
char *response_json = NULL;
audd_advanced_raw_request(client, "newMethodName", params, &response_json);
/* response_json is the raw JSON body. Parse with whatever you prefer. */
audd_string_free(response_json);
```

## Memory model

- Every `audd_*_new` / `audd_*_recognize` / `audd_*_list` function
  documents whether the caller owns the returned handle and which
  `_free` function releases it.
- Strings returned by `_get_*` accessors are owned by the parent handle.
  Copy them with `strdup` if you want them to outlive the handle.
- `audd_string_free` releases heap strings returned by accessors that
  explicitly hand off ownership (`audd_streams_get_callback_url`,
  `audd_advanced_raw_request`). It's NULL-safe.
- One client can be shared across threads. After a call that failed,
  `audd_last_error_message`, `audd_last_error_code` and
  `audd_last_request_id` return the error of the calling thread's own call,
  whatever other threads do in the meantime.
- `audd_client_free` must not run while another thread is still using the
  client: to stop calls running elsewhere, call
  `audd_client_close(client)` (they return `AUDD_ERR_CLOSED`, or `AUDD_OK`
  for a longpoll), wait for those threads to return, then free it.

## License & support

MIT — see [LICENSE](./LICENSE). Security policy: [SECURITY.md](./SECURITY.md).

Vendored: [cJSON](https://github.com/DaveGamble/cJSON) (MIT) for JSON
parsing; [Unity](https://github.com/ThrowTheSwitch/Unity) (MIT) for tests.

Bug reports and PRs welcome. For account / API questions, email
api@audd.io.
