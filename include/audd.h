/*
 * audd.h - Official C SDK for the AudD music recognition API.
 *
 * Identify music from a short audio clip, a long audio file, or a live
 * stream. See https://docs.audd.io for the API itself.
 *
 * Copyright (c) 2026 AudD, LLC (https://audd.io). Licensed under the MIT license. See LICENSE.
 */
#ifndef AUDD_H
#define AUDD_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) || defined(__CYGWIN__)
#  if defined(AUDD_BUILDING_DLL)
#    define AUDD_API __declspec(dllexport)
#  elif defined(AUDD_USING_DLL)
#    define AUDD_API __declspec(dllimport)
#  else
#    define AUDD_API
#  endif
#else
#  if defined(__GNUC__) && (__GNUC__ >= 4)
#    define AUDD_API __attribute__((visibility("default")))
#  else
#    define AUDD_API
#  endif
#endif

/* ---------------------------------------------------------------------- *
 * Version and SDK metadata                                                *
 * ---------------------------------------------------------------------- */

/** SDK semantic version string, e.g. "1.5.2". */
AUDD_API const char *audd_version(void);

/* ---------------------------------------------------------------------- *
 * Allocator hook                                                          *
 * ---------------------------------------------------------------------- *
 *
 * Embedders can plug in their own allocator (arena, tracking, custom
 * pool). Defaults to libc malloc / free / realloc. Setting the allocator
 * is NOT thread-safe; do it once at process start before any other audd_*
 * call. Allocator functions must follow C99 semantics: malloc(0) may
 * return NULL or a unique pointer, free(NULL) is a no-op, realloc(p, 0)
 * is implementation-defined.
 *
 * realloc_fn is optional. When you supply malloc_fn and free_fn but leave
 * realloc_fn NULL, the SDK emulates realloc on top of malloc/free (allocate,
 * copy the smaller of old/new size, free). Emulated blocks carry a small
 * internal, maximally-aligned size header so only the still-valid bytes are
 * copied; this is fully internal and does not affect the pointers or sizes
 * seen by your malloc_fn/free_fn beyond that header. Supplying realloc_fn
 * avoids the emulation entirely.
 */

typedef struct {
    void *(*malloc_fn)(size_t size);
    void  (*free_fn)(void *ptr);
    void *(*realloc_fn)(void *ptr, size_t size);
} audd_allocator_t;

/** Replace the global allocator. Pass NULL to restore libc defaults. */
AUDD_API void audd_set_allocator(const audd_allocator_t *alloc);

/* ---------------------------------------------------------------------- *
 * Error model                                                             *
 * ---------------------------------------------------------------------- */

/**
 * Error sentinel returned from every fallible audd_* call.
 *
 * Switch on the category without parsing strings. Use
 * audd_last_error_message(client) / audd_last_error_code(client) for the
 * human-readable detail and the AudD numeric error code (e.g. 901, 904).
 */
typedef enum {
    AUDD_OK                          = 0,
    AUDD_ERR_AUTHENTICATION          = 1,  /* codes 900 / 901 / 903    */
    AUDD_ERR_QUOTA                   = 2,  /* code 902 (see STREAM_LIMIT) */
    AUDD_ERR_SUBSCRIPTION            = 3,  /* codes 904 / 905          */
    AUDD_ERR_CUSTOM_CATALOG_ACCESS   = 4,  /* 904/905 in catalog ctx   */
    AUDD_ERR_INVALID_REQUEST         = 5,  /* 50 / 51 / 600-602 / 612 / 7xx / 906 */
    AUDD_ERR_INVALID_AUDIO           = 6,  /* 300 / 400 / 500          */
    AUDD_ERR_RATE_LIMIT              = 7,  /* 611 / 613 / 614          */
    AUDD_ERR_STREAM_LIMIT            = 8,  /* 610; 902 from audd_streams_add */
    AUDD_ERR_NOT_RELEASED            = 9,  /* 907                      */
    AUDD_ERR_BLOCKED                 = 10, /* 19 / 31337               */
    AUDD_ERR_NEEDS_UPDATE            = 11, /* 20                       */
    AUDD_ERR_SERVER                  = 12, /* 5xx, non-JSON gateway    */
    AUDD_ERR_CONNECTION              = 13, /* DNS / TCP / TLS / timeout */
    AUDD_ERR_SERIALIZATION           = 14, /* 2xx with unparseable JSON */
    AUDD_ERR_INVALID_ARGUMENT        = 15, /* SDK-side: bad arg        */
    AUDD_ERR_OUT_OF_MEMORY           = 16,
    AUDD_ERR_IO                      = 17, /* file open/read failure   */
    AUDD_ERR_CLOSED                  = 18, /* client closed (audd_client_close) */
    AUDD_ERR_NOT_FOUND               = 19  /* no result for query      */
} audd_error_t;

/** Stable text for an error sentinel. Never NULL. */
AUDD_API const char *audd_error_string(audd_error_t err);

/* ---------------------------------------------------------------------- *
 * Streaming-provider enum                                                  *
 * ---------------------------------------------------------------------- */

typedef enum {
    AUDD_PROVIDER_SPOTIFY     = 0,
    AUDD_PROVIDER_APPLE_MUSIC = 1,
    AUDD_PROVIDER_DEEZER      = 2,
    AUDD_PROVIDER_NAPSTER     = 3, /* Deprecated: Napster has shut down; there are no links to it. */
    AUDD_PROVIDER_YOUTUBE     = 4
} audd_provider_t;

/* ---------------------------------------------------------------------- *
 * Opaque handles                                                           *
 * ---------------------------------------------------------------------- */

/** AudD client. Construct with audd_client_new. */
typedef struct audd_client audd_client_t;

/** Result of a single recognize call. Owns its returned strings. */
typedef struct audd_recognition audd_recognition_t;

/** Result of a recognizeEnterprise call: a list of matches. */
typedef struct audd_enterprise_result audd_enterprise_result_t;

/** One match within an enterprise result. Borrowed from the parent result. */
typedef struct audd_enterprise_match audd_enterprise_match_t;

/** Stream descriptor returned by audd_streams_list. */
typedef struct audd_stream audd_stream_t;

/** Vector of audd_stream_t entries. Owns its items. */
typedef struct audd_stream_list audd_stream_list_t;

/** Parsed stream-callback recognition match. */
typedef struct audd_stream_callback_match audd_stream_callback_match_t;

/** One song candidate inside a stream-callback match. */
typedef struct audd_stream_callback_song audd_stream_callback_song_t;

/** Parsed stream-callback notification (lifecycle event). */
typedef struct audd_stream_callback_notification audd_stream_callback_notification_t;

/** One stored play of a song on a stream. */
typedef struct audd_stream_play audd_stream_play_t;

/** One page of stored plays. Owns its plays. */
typedef struct audd_stream_plays_page audd_stream_plays_page_t;

/** Airplay report. Owns its rows. */
typedef struct audd_stream_report audd_stream_report_t;

/** How often one song was played: a row of an airplay report. */
typedef struct audd_stream_report_row audd_stream_report_row_t;

/** Airplay report as a CSV or Excel file. */
typedef struct audd_stream_report_file audd_stream_report_file_t;

/** One song in your custom catalog. */
typedef struct audd_catalog_song audd_catalog_song_t;

/** The songs in your custom catalog. Owns its songs. */
typedef struct audd_catalog_song_list audd_catalog_song_list_t;

/** Result of audd_advanced_find_lyrics: vector of LyricsResult entries. */
typedef struct audd_lyrics_list audd_lyrics_list_t;
typedef struct audd_lyrics_result audd_lyrics_result_t;

/** Longpoll handle. See audd_longpoll_new / audd_longpoll_close. */
typedef struct audd_longpoll audd_longpoll_t;

/* ---------------------------------------------------------------------- *
 * Client lifecycle                                                         *
 * ---------------------------------------------------------------------- */

typedef struct {
    /** Per-request timeout for the standard endpoint. Default: 60s. */
    long standard_timeout_seconds;
    /** Per-request timeout for the enterprise endpoint. Default: 3600s (1h). */
    long enterprise_timeout_seconds;
    /** Maximum retry attempts (incl. first try). Default: 3. */
    int max_attempts;
    /** Initial backoff in milliseconds (geometric). Default: 500ms. */
    long backoff_ms;
    /** Optional User-Agent suffix appended after "audd-c/<ver>". */
    const char *user_agent_suffix;
    /** Optional CA bundle path for libcurl (overrides system default). */
    const char *ca_bundle_path;
} audd_options_t;

/** Sane defaults for audd_options_t. */
AUDD_API audd_options_t audd_options_default(void);

/**
 * Build a client with the given API token and options.
 *
 * If api_token is NULL or empty, the SDK reads AUDD_API_TOKEN from the
 * environment. If that's also unset, the client is still constructed; the
 * first network call returns AUDD_ERR_AUTHENTICATION.
 *
 * options may be NULL (uses audd_options_default()). The options struct
 * is copied.
 *
 * Thread-safety: audd_client_t is safe to share across threads. Multiple
 * requests may run concurrently on one client, and audd_client_set_api_token
 * may be called from another thread while requests are in flight: each
 * request snapshots the token before building its body, so a rotation never
 * corrupts an in-flight request (it uses whichever token was current when it
 * started). After a call that failed, each thread reads the error of its own
 * call; see audd_last_error_message. A call running on one thread can be
 * cancelled from another with audd_client_close (every call on the client) or
 * audd_longpoll_close (one longpoll subscription).
 *
 * Returns NULL only on out-of-memory.
 */
AUDD_API audd_client_t *audd_client_new(const char *api_token,
                                        const audd_options_t *options);

/** Like audd_client_new, but writes AUDD_ERR_AUTHENTICATION when no token
 *  is configured. Returns NULL when err is set, else a fresh client. */
AUDD_API audd_client_t *audd_client_new_strict(const char *api_token,
                                               const audd_options_t *options,
                                               audd_error_t *err);

/**
 * Cancel every call running on `client` and make later calls return
 * AUDD_ERR_CLOSED. A running request is aborted within about a second; a
 * call it cancels returns AUDD_ERR_CLOSED, and a running longpoll returns
 * AUDD_OK. Safe to call from any thread while calls are running, and from a
 * signal handler. Idempotent. Doesn't free the client: once every thread
 * using it has returned, call audd_client_free.
 */
AUDD_API void audd_client_close(audd_client_t *client);

/** Free the client and all resources. NULL-safe. No other thread may be
 *  using the client: to stop calls running on other threads, call
 *  audd_client_close and wait for those threads to return first. */
AUDD_API void audd_client_free(audd_client_t *client);

/** Rotate the API token. Returns AUDD_ERR_INVALID_ARGUMENT for NULL/empty
 *  inputs. Safe to call while requests are in flight on other threads: each
 *  request snapshots the token before use, so in-flight requests complete
 *  with whichever token was current when they started. */
AUDD_API audd_error_t audd_client_set_api_token(audd_client_t *client,
                                                const char *new_token);

/** Receives the API's message about a deprecated parameter; `message` is
 *  valid only during the call. */
typedef void (*audd_on_deprecation_fn)(const char *message, void *user_data);

/** Hand the API's message about a deprecated parameter in a request (code 51)
 *  to `on_deprecation`; the request itself is answered as before. Without a
 *  function (NULL, the default), the SDK writes the message to stderr. It is
 *  called on the thread that made the request. Set it before the client is
 *  used. */
AUDD_API void audd_client_set_on_deprecation(audd_client_t *client,
                                             audd_on_deprecation_fn on_deprecation,
                                             void *user_data);

/** Borrowed pointer to the in-effect API token. NULL when none set. The
 *  returned pointer is valid only until the next audd_client_set_api_token
 *  on this client; do not read it concurrently with a rotation on another
 *  thread. */
AUDD_API const char *audd_client_api_token(const audd_client_t *client);

/** Why the last call on `client` failed. Never NULL; "" when it didn't fail.
 *
 *  If this thread's own last call on `client` failed, it's the message of
 *  that call, whatever other threads do with the client. Otherwise it's the
 *  message of the client's most recent call, which can be another thread's:
 *  so you can also read it in a thread that waited for the one that made the
 *  call.
 *
 *  The returned pointer is BORROWED: the text stays until the next call of the
 *  thread whose call failed, and it's freed with the client. Copy it (e.g.
 *  strdup) if you need it longer. The client keeps the errors of the 256
 *  threads that used it last. */
AUDD_API const char *audd_last_error_message(const audd_client_t *client);

/** AudD numeric error code of the call that audd_last_error_message is about
 *  (e.g. 901). 0 when no error or when failure was SDK-local (not from the
 *  API). */
AUDD_API int audd_last_error_code(const audd_client_t *client);

/** X-Request-Id of the last response to that call, if any. BORROWED, like the
 *  text of audd_last_error_message. "" if none. */
AUDD_API const char *audd_last_request_id(const audd_client_t *client);

/* ---------------------------------------------------------------------- *
 * Source helper                                                            *
 * ---------------------------------------------------------------------- *
 *
 * Callers identify audio with one of three source types:
 *   - URL: starts with "http://" or "https://"
 *   - File path: an existing path on disk
 *   - In-memory bytes
 *
 * audd_recognize() takes a single `source` C-string that auto-detects URL
 * vs. file path. Use audd_recognize_bytes() for in-memory data.
 */

/* ---------------------------------------------------------------------- *
 * Recognition (short clip)                                                 *
 * ---------------------------------------------------------------------- */

typedef struct {
    /** NULL-terminated array of strings; e.g. {"apple_music","spotify",NULL}.
     *  Pass NULL or {NULL} for the default lean response. */
    const char **return_metadata;
    /** ISO country market code. NULL: server default ("us"). */
    const char *market;
    /** Additional form fields the typed params don't cover, as a
     *  NULL-terminated alternating key/value array: {"k1","v1","k2","v2",NULL}.
     *  Typed params win on collision. NULL to send no extras. */
    const char **extra_parameters;
} audd_recognize_options_t;

/**
 * Recognize a short audio clip from a URL or local file path.
 *
 * `source` must be a URL (http:// or https://) or an existing file path.
 *
 * `out_result` is set to a freshly allocated audd_recognition_t* on a
 * positive match (caller frees with audd_recognition_free), to NULL on a
 * "no match" success response, or unchanged on error. err return value
 * disambiguates the three cases:
 *   - AUDD_OK + *out_result != NULL: match
 *   - AUDD_OK + *out_result == NULL: no match
 *   - AUDD_ERR_*: error (use audd_last_error_message)
 *
 * options may be NULL (defaults). Thread-safety: safe to call concurrently
 * with itself and with audd_client_set_api_token on another thread.
 */
AUDD_API audd_error_t audd_recognize(audd_client_t *client,
                                     const char *source,
                                     const audd_recognize_options_t *options,
                                     audd_recognition_t **out_result);

/** Recognize from in-memory bytes. The buffer is copied; safe to free
 *  after the call returns. Same out_result semantics as audd_recognize. */
AUDD_API audd_error_t audd_recognize_bytes(audd_client_t *client,
                                           const void *data,
                                           size_t size,
                                           const audd_recognize_options_t *options,
                                           audd_recognition_t **out_result);

/** Free a recognition result. NULL-safe. */
AUDD_API void audd_recognition_free(audd_recognition_t *r);

/* Recognition getters: returned strings are owned by `r`: copy if needed
 * to outlive the result. NULL is returned for absent fields. */

AUDD_API const char *audd_recognition_get_timecode(const audd_recognition_t *r);
AUDD_API const char *audd_recognition_get_artist(const audd_recognition_t *r);
AUDD_API const char *audd_recognition_get_title(const audd_recognition_t *r);
AUDD_API const char *audd_recognition_get_album(const audd_recognition_t *r);
AUDD_API const char *audd_recognition_get_release_date(const audd_recognition_t *r);
AUDD_API const char *audd_recognition_get_label(const audd_recognition_t *r);
AUDD_API const char *audd_recognition_get_song_link(const audd_recognition_t *r);
AUDD_API const char *audd_recognition_get_isrc(const audd_recognition_t *r);
AUDD_API const char *audd_recognition_get_upc(const audd_recognition_t *r);

/** Custom-DB matches set audio_id; public-DB matches set artist/title.
 *  audd_recognition_has_audio_id reports whether audio_id was returned.
 *  audd_recognition_get_audio_id64 returns it (0 when absent).
 *  audd_recognition_get_audio_id does, too, but returns 0 for an audio_id that
 *  doesn't fit into an int. */
AUDD_API int     audd_recognition_has_audio_id(const audd_recognition_t *r);
AUDD_API int64_t audd_recognition_get_audio_id64(const audd_recognition_t *r);
AUDD_API int     audd_recognition_get_audio_id(const audd_recognition_t *r);
AUDD_API int audd_recognition_is_public_match(const audd_recognition_t *r);
AUDD_API int audd_recognition_is_custom_match(const audd_recognition_t *r);

/** Full unparsed JSON for the result block. Owned by `r`. */
AUDD_API const char *audd_recognition_raw_response(const audd_recognition_t *r);

/** Read a field outside the getters above from the result by JSON key. The
 *  returned string is the field's raw JSON (string-quoted, number, or
 *  object/array source). NULL when key not present. Owned by `r`. */
AUDD_API const char *audd_recognition_extra(const audd_recognition_t *r,
                                            const char *key);

/** Cover-art URL for lis.tn-hosted song_links; NULL otherwise. Owned by `r`. */
AUDD_API const char *audd_recognition_thumbnail_url(audd_recognition_t *r);

/** lis.tn redirect (or direct provider URL when metadata block is requested)
 *  for the named provider. NULL when no resolvable URL. Owned by `r`. */
AUDD_API const char *audd_recognition_streaming_url(audd_recognition_t *r,
                                                    audd_provider_t provider);

/** First available preview URL across requested providers (apple_music,
 *  spotify, deezer in priority order). NULL if none. Owned by `r`. */
AUDD_API const char *audd_recognition_preview_url(audd_recognition_t *r);

/* Optional metadata blocks. Pointers may be NULL. Each block is owned by
 * `r`. Sub-getters return NULL / 0 for absent fields. */

typedef struct audd_apple_music audd_apple_music_t;
typedef struct audd_spotify audd_spotify_t;
typedef struct audd_deezer audd_deezer_t;
typedef struct audd_napster audd_napster_t;
typedef struct audd_musicbrainz_entry audd_musicbrainz_entry_t;

AUDD_API const audd_apple_music_t *audd_recognition_apple_music(const audd_recognition_t *r);
AUDD_API const audd_spotify_t     *audd_recognition_spotify(const audd_recognition_t *r);
AUDD_API const audd_deezer_t      *audd_recognition_deezer(const audd_recognition_t *r);
/* Deprecated: Napster has shut down, and the API no longer returns its data. */
AUDD_API const audd_napster_t     *audd_recognition_napster(const audd_recognition_t *r);
AUDD_API size_t                    audd_recognition_musicbrainz_count(const audd_recognition_t *r);
AUDD_API const audd_musicbrainz_entry_t *audd_recognition_musicbrainz_at(const audd_recognition_t *r, size_t i);

/* Apple Music block getters. */
AUDD_API const char *audd_apple_music_get_artist_name(const audd_apple_music_t *m);
AUDD_API const char *audd_apple_music_get_url(const audd_apple_music_t *m);
AUDD_API int         audd_apple_music_get_duration_ms(const audd_apple_music_t *m);
AUDD_API const char *audd_apple_music_get_name(const audd_apple_music_t *m);
AUDD_API const char *audd_apple_music_get_isrc(const audd_apple_music_t *m);
AUDD_API const char *audd_apple_music_get_album_name(const audd_apple_music_t *m);
AUDD_API int         audd_apple_music_get_track_number(const audd_apple_music_t *m);
AUDD_API const char *audd_apple_music_get_release_date(const audd_apple_music_t *m);
AUDD_API const char *audd_apple_music_extra(const audd_apple_music_t *m, const char *key);

/* Spotify block getters. */
AUDD_API const char *audd_spotify_get_id(const audd_spotify_t *m);
AUDD_API const char *audd_spotify_get_name(const audd_spotify_t *m);
AUDD_API int         audd_spotify_get_duration_ms(const audd_spotify_t *m);
AUDD_API int         audd_spotify_get_explicit(const audd_spotify_t *m);
AUDD_API int         audd_spotify_get_popularity(const audd_spotify_t *m);
AUDD_API int         audd_spotify_get_track_number(const audd_spotify_t *m);
AUDD_API const char *audd_spotify_get_type(const audd_spotify_t *m);
AUDD_API const char *audd_spotify_get_uri(const audd_spotify_t *m);
AUDD_API const char *audd_spotify_extra(const audd_spotify_t *m, const char *key);

/* Deezer block getters. */
AUDD_API int         audd_deezer_get_id(const audd_deezer_t *m);
AUDD_API const char *audd_deezer_get_title(const audd_deezer_t *m);
AUDD_API int         audd_deezer_get_duration(const audd_deezer_t *m);
AUDD_API const char *audd_deezer_get_link(const audd_deezer_t *m);
AUDD_API const char *audd_deezer_extra(const audd_deezer_t *m, const char *key);

/* Napster block getters. Deprecated, like audd_recognition_napster. */
AUDD_API const char *audd_napster_get_id(const audd_napster_t *m);
AUDD_API const char *audd_napster_get_name(const audd_napster_t *m);
AUDD_API const char *audd_napster_get_isrc(const audd_napster_t *m);
AUDD_API const char *audd_napster_get_artist_name(const audd_napster_t *m);
AUDD_API const char *audd_napster_get_album_name(const audd_napster_t *m);

/* MusicBrainz entry getters. */
AUDD_API const char *audd_musicbrainz_get_id(const audd_musicbrainz_entry_t *m);
AUDD_API const char *audd_musicbrainz_get_title(const audd_musicbrainz_entry_t *m);
AUDD_API int         audd_musicbrainz_get_length(const audd_musicbrainz_entry_t *m);
AUDD_API const char *audd_musicbrainz_get_score(const audd_musicbrainz_entry_t *m);

/* ---------------------------------------------------------------------- *
 * Recognition (long file, enterprise)                                      *
 * ---------------------------------------------------------------------- */

/* Start from audd_enterprise_options_default(): a zero-initialised struct
 * sends skip=0, every=0, limit=0, skip_first_seconds=0, use_timecode=false
 * and accurate_offsets=false. */
typedef struct {
    const char **return_metadata;
    /** Optional: -1 means "not set"; otherwise sent verbatim. */
    int skip;
    int every;
    int limit;
    int skip_first_seconds;
    /** Tri-state: -1 absent, 0 false, 1 true. */
    int use_timecode;
    /** Tri-state: -1 absent, 0 false, 1 true. Defaults to 1 (on) so
     *  start_seconds/end_seconds are precise; set 0 to opt out. */
    int accurate_offsets;
    /** Additional form fields the typed params don't cover, as a
     *  NULL-terminated alternating key/value array. Typed params win on
     *  collision. NULL to send no extras. */
    const char **extra_parameters;
} audd_enterprise_options_t;

/** Defaults: numeric fields -1 (= "not set"), except accurate_offsets, which
 *  defaults to 1 (on) so start_seconds/end_seconds are precise. */
AUDD_API audd_enterprise_options_t audd_enterprise_options_default(void);

AUDD_API audd_error_t audd_recognize_enterprise(audd_client_t *client,
                                                const char *source,
                                                const audd_enterprise_options_t *options,
                                                audd_enterprise_result_t **out_result);

AUDD_API audd_error_t audd_recognize_enterprise_bytes(audd_client_t *client,
                                                      const void *data,
                                                      size_t size,
                                                      const audd_enterprise_options_t *options,
                                                      audd_enterprise_result_t **out_result);

AUDD_API void audd_enterprise_result_free(audd_enterprise_result_t *r);

/** Number of matches across all chunks. */
AUDD_API size_t audd_enterprise_result_count(const audd_enterprise_result_t *r);

/** Borrowed pointer to the i-th match. NULL if i out of range. */
AUDD_API const audd_enterprise_match_t *audd_enterprise_result_at(const audd_enterprise_result_t *r, size_t i);

/* Enterprise match getters. */
AUDD_API int         audd_enterprise_match_get_score(const audd_enterprise_match_t *m);
AUDD_API const char *audd_enterprise_match_get_timecode(const audd_enterprise_match_t *m);
AUDD_API const char *audd_enterprise_match_get_artist(const audd_enterprise_match_t *m);
AUDD_API const char *audd_enterprise_match_get_title(const audd_enterprise_match_t *m);
AUDD_API const char *audd_enterprise_match_get_album(const audd_enterprise_match_t *m);
AUDD_API const char *audd_enterprise_match_get_release_date(const audd_enterprise_match_t *m);
AUDD_API const char *audd_enterprise_match_get_label(const audd_enterprise_match_t *m);
AUDD_API const char *audd_enterprise_match_get_isrc(const audd_enterprise_match_t *m);
AUDD_API const char *audd_enterprise_match_get_upc(const audd_enterprise_match_t *m);
AUDD_API const char *audd_enterprise_match_get_song_link(const audd_enterprise_match_t *m);
AUDD_API int         audd_enterprise_match_get_start_offset(const audd_enterprise_match_t *m);
AUDD_API int         audd_enterprise_match_get_end_offset(const audd_enterprise_match_t *m);

/** Custom-catalog matches set audio_id; public-catalog matches set artist/title.
 *  audd_enterprise_match_has_audio_id reports whether audio_id was returned.
 *  audd_enterprise_match_get_audio_id64 returns it (0 when absent).
 *  audd_enterprise_match_get_audio_id does, too, but returns 0 for an audio_id
 *  that doesn't fit into an int. */
AUDD_API int         audd_enterprise_match_has_audio_id(const audd_enterprise_match_t *m);
AUDD_API int64_t     audd_enterprise_match_get_audio_id64(const audd_enterprise_match_t *m);
AUDD_API int         audd_enterprise_match_get_audio_id(const audd_enterprise_match_t *m);
AUDD_API int         audd_enterprise_match_is_public_match(const audd_enterprise_match_t *m);
AUDD_API int         audd_enterprise_match_is_custom_match(const audd_enterprise_match_t *m);

/** Where the match plays in the user's file, in seconds (the chunk's position
 *  plus the fragment-relative offset). Returns -1.0 when unknown (the chunk
 *  carried no usable offset, or, for the end, the match has no end_offset);
 *  real file positions are always >= 0. Precise
 *  because the SDK requests accurate offsets by default. start_offset/
 *  end_offset above are the raw fragment-relative milliseconds behind these. */
AUDD_API double      audd_enterprise_match_get_start_seconds(const audd_enterprise_match_t *m);
AUDD_API double      audd_enterprise_match_get_end_seconds(const audd_enterprise_match_t *m);

/** Read a field outside the typed surface (a metadata block requested via
 *  return_metadata, or any new field) by JSON key: the field's raw JSON
 *  (string-quoted, number, or object/array source). NULL when the key is
 *  absent or has a typed getter above. Owned by the result. */
AUDD_API const char *audd_enterprise_match_extra(const audd_enterprise_match_t *m,
                                                 const char *key);

/** Cover-art URL for lis.tn-hosted song_links; NULL otherwise. Borrowed. */
AUDD_API const char *audd_enterprise_match_thumbnail_url(const audd_enterprise_match_t *m);

/** lis.tn redirect URL for a streaming provider. NULL when not on lis.tn. */
AUDD_API const char *audd_enterprise_match_streaming_url(const audd_enterprise_match_t *m,
                                                          audd_provider_t provider);

/* ---------------------------------------------------------------------- *
 * Streams: management                                                      *
 * ---------------------------------------------------------------------- */

typedef struct {
    /** NULL-terminated array of provider strings. NULL = no return param. */
    const char **return_metadata;
    /** Additional form fields the typed params don't cover, as a
     *  NULL-terminated alternating key/value array. Typed params (`url`) win
     *  on collision. NULL to send no extras. */
    const char **extra_parameters;
} audd_streams_set_callback_url_options_t;

AUDD_API audd_error_t audd_streams_set_callback_url(audd_client_t *client,
                                                     const char *url,
                                                     const audd_streams_set_callback_url_options_t *options);

/**
 * Fetch the configured callback URL. Caller frees the returned string with
 * audd_string_free.
 *
 * When the account has no callback URL configured, the API answers with
 * code 19: this returns AUDD_ERR_BLOCKED, audd_last_error_code() is 19, and
 * the message says no callback URL is configured. On AUDD_OK, *out_url may
 * still be NULL when the response carries no URL.
 */
AUDD_API audd_error_t audd_streams_get_callback_url(audd_client_t *client,
                                                     char **out_url);

/** Free a heap string returned by audd_streams_get_callback_url and other
 *  audd_*_string getters. NULL-safe. */
AUDD_API void audd_string_free(char *s);

typedef struct {
    const char *url;
    int radio_id;
    /** NULL or "": server default (callback at song end). "before": at start. */
    const char *callbacks;
    /** Additional form fields the typed params don't cover, as a
     *  NULL-terminated alternating key/value array. Typed params (`url`,
     *  `radio_id`, `callbacks`) win on collision. NULL to send no extras. */
    const char **extra_parameters;
} audd_add_stream_request_t;

/** Returns AUDD_ERR_STREAM_LIMIT when the account is at its stream limit
 *  (the API answers 610, or 902 for addStream). */
AUDD_API audd_error_t audd_streams_add(audd_client_t *client,
                                        const audd_add_stream_request_t *req);

AUDD_API audd_error_t audd_streams_set_url(audd_client_t *client,
                                            int radio_id,
                                            const char *url);

AUDD_API audd_error_t audd_streams_delete(audd_client_t *client,
                                           int radio_id);

AUDD_API audd_error_t audd_streams_list(audd_client_t *client,
                                         audd_stream_list_t **out_list);

AUDD_API void   audd_stream_list_free(audd_stream_list_t *list);
AUDD_API size_t audd_stream_list_count(const audd_stream_list_t *list);
AUDD_API const audd_stream_t *audd_stream_list_at(const audd_stream_list_t *list, size_t i);

AUDD_API int         audd_stream_get_radio_id(const audd_stream_t *s);
AUDD_API const char *audd_stream_get_url(const audd_stream_t *s);
AUDD_API int         audd_stream_get_running(const audd_stream_t *s);
AUDD_API const char *audd_stream_get_longpoll_category(const audd_stream_t *s);

/* ---------------------------------------------------------------------- *
 * Streams: callback parsing                                                *
 * ---------------------------------------------------------------------- */

/**
 * Parse a callback POST body into either a typed match or a typed
 * notification. On success, exactly one of out_match / out_notification
 * is set non-NULL; the other stays NULL. For a body that is neither, returns
 * AUDD_ERR_SERIALIZATION and says why in out_error_message.
 *
 * Caller frees the non-NULL output with the matching _free function, and the
 * message with audd_string_free. All three accept NULL.
 *
 * A match is one play of a song: audd_stream_callback_match_get_song is the
 * top match, and the alternatives are other candidates for the same play.
 */
AUDD_API audd_error_t audd_parse_callback(const void *body,
                                          size_t size,
                                          audd_stream_callback_match_t **out_match,
                                          audd_stream_callback_notification_t **out_notification,
                                          char **out_error_message);

AUDD_API void audd_stream_callback_match_free(audd_stream_callback_match_t *m);
AUDD_API void audd_stream_callback_notification_free(audd_stream_callback_notification_t *n);

/* Stream callback match getters. */
AUDD_API int64_t     audd_stream_callback_match_get_radio_id(const audd_stream_callback_match_t *m);
AUDD_API const char *audd_stream_callback_match_get_timestamp(const audd_stream_callback_match_t *m);
AUDD_API int         audd_stream_callback_match_get_play_length(const audd_stream_callback_match_t *m);

/** Top match. Owned by `m`. Never NULL on a successfully parsed match. */
AUDD_API const audd_stream_callback_song_t *audd_stream_callback_match_get_song(const audd_stream_callback_match_t *m);

/** Number of other candidates for the same play. May be 0. They may have a
 *  different artist or title from the top match. */
AUDD_API size_t audd_stream_callback_match_alternatives_count(const audd_stream_callback_match_t *m);
AUDD_API const audd_stream_callback_song_t *audd_stream_callback_match_get_alternative(const audd_stream_callback_match_t *m, size_t i);

/** Full unparsed JSON for the callback body, or for the stored play. Owned by `m`. */
AUDD_API const char *audd_stream_callback_match_raw_response(const audd_stream_callback_match_t *m);

/* Stream callback song getters. */
AUDD_API int         audd_stream_callback_song_get_score(const audd_stream_callback_song_t *s);
AUDD_API const char *audd_stream_callback_song_get_artist(const audd_stream_callback_song_t *s);
AUDD_API const char *audd_stream_callback_song_get_title(const audd_stream_callback_song_t *s);
AUDD_API const char *audd_stream_callback_song_get_album(const audd_stream_callback_song_t *s);
AUDD_API const char *audd_stream_callback_song_get_release_date(const audd_stream_callback_song_t *s);
AUDD_API const char *audd_stream_callback_song_get_label(const audd_stream_callback_song_t *s);
AUDD_API const char *audd_stream_callback_song_get_song_link(const audd_stream_callback_song_t *s);
AUDD_API const char *audd_stream_callback_song_get_isrc(const audd_stream_callback_song_t *s);
AUDD_API const char *audd_stream_callback_song_get_upc(const audd_stream_callback_song_t *s);

/** Custom-catalog matches carry audio_id instead of artist/title.
 *  audd_stream_callback_song_has_audio_id reports whether it was returned;
 *  audd_stream_callback_song_get_audio_id64 returns it (0 when absent);
 *  audd_stream_callback_song_get_audio_id does, too, but returns 0 for an
 *  audio_id that doesn't fit into an int. */
AUDD_API int         audd_stream_callback_song_has_audio_id(const audd_stream_callback_song_t *s);
AUDD_API int64_t     audd_stream_callback_song_get_audio_id64(const audd_stream_callback_song_t *s);
AUDD_API int         audd_stream_callback_song_get_audio_id(const audd_stream_callback_song_t *s);

/** Read a field outside the typed surface by JSON key, for example the
 *  "apple_music" or "spotify" block requested via the callback URL's
 *  return_metadata: the field's raw JSON (string-quoted, number, or
 *  object/array source). NULL when the key is absent or has a typed getter
 *  above. Owned by the parent match. */
AUDD_API const char *audd_stream_callback_song_extra(const audd_stream_callback_song_t *s,
                                                     const char *key);

/* Stream callback notification getters. */
AUDD_API int         audd_stream_callback_notification_get_radio_id(const audd_stream_callback_notification_t *n);
/** -1 absent, 0 false, 1 true. */
AUDD_API int         audd_stream_callback_notification_get_stream_running(const audd_stream_callback_notification_t *n);
AUDD_API int         audd_stream_callback_notification_get_code(const audd_stream_callback_notification_t *n);
AUDD_API const char *audd_stream_callback_notification_get_message(const audd_stream_callback_notification_t *n);
AUDD_API int         audd_stream_callback_notification_get_time(const audd_stream_callback_notification_t *n);
AUDD_API const char *audd_stream_callback_notification_raw_response(const audd_stream_callback_notification_t *n);

/* ---------------------------------------------------------------------- *
 * Streams: stored plays and airplay reports                                *
 * ---------------------------------------------------------------------- *
 *
 * AudD stores the plays of all of your streams for 13 months, if your account
 * has a callback URL (https://audd.tech/empty/ is enough). The first plays
 * are from December 19, 2026.
 *
 * Times are in seconds since 1970 (UTC), like those from time(), and 0 means
 * "not given". A range has the plays that started at from_time or later, and
 * before to_time. To turn a date into such a time, use timegm: it reads the
 * date as UTC. Not every C library has it; on Windows, it's _mkgmtime. mktime
 * reads the date as local time.
 *
 * Begin with zeroed options and set what you need:
 *   audd_streams_plays_options_t options = {0};
 *
 * A request for plays waits up to 90 seconds for the answer, and one for a
 * report up to 150, or for the client's standard_timeout_seconds if that's
 * longer.
 */

typedef struct {
    /** The IDs of the streams, and how many there are. NULL and 0: all of
     *  your streams, also the ones you've deleted. */
    const int *radio_ids;
    size_t     radio_id_count;
    /** 0: 24 hours before to_time. The range can be of any length. */
    int64_t from_time;
    /** 0: now. */
    int64_t to_time;
    /** "asc" for the oldest plays first, "desc" for the newest. NULL: "asc". */
    const char *order;
    /** How many plays each request asks for, up to 1000. 0: 100. A larger
     *  number is faster, but if your callbacks have data from Apple Music or
     *  Spotify, 1000 plays can be 12 MB. */
    int page_size;
    /** Additional form fields the typed params don't cover, as a
     *  NULL-terminated alternating key/value array. Typed params win on
     *  collision. NULL to send no extras. */
    const char **extra_parameters;
} audd_streams_plays_options_t;

/** Gets one play; it's valid only during the call. Return 0 to go on, or
 *  another value to stop. */
typedef int (*audd_on_play_fn)(const audd_stream_play_t *play, void *ud);

/**
 * Call on_play for each play in a time range, one after another, on this
 * thread. The pages are requested one by one, when they're needed, and only
 * one of them is in memory.
 *
 * options may be NULL. Returns AUDD_OK after the last play, and when on_play
 * has stopped it. When a request fails, returns its error; on_play has had the
 * plays from the requests before it. After audd_client_close, there are no
 * more calls, and it returns AUDD_ERR_CLOSED.
 */
AUDD_API audd_error_t audd_streams_plays(audd_client_t *client,
                                         const audd_streams_plays_options_t *options,
                                         audd_on_play_fn on_play,
                                         void *user_data);

typedef struct {
    /** As in audd_streams_plays_options_t, but the range can be up to 93 days
     *  long. */
    const int  *radio_ids;
    size_t      radio_id_count;
    int64_t     from_time;
    int64_t     to_time;
    const char *order;
    /** How many plays you want on the page, up to 1000. 0: 100. */
    int limit;
    /** audd_stream_plays_page_get_next_cursor of the page before this one.
     *  Only limit is needed with it. NULL: the first page. */
    const char *cursor;
    /** Additional form fields the typed params don't cover, as a
     *  NULL-terminated alternating key/value array. Typed params win on
     *  collision. NULL to send no extras. */
    const char **extra_parameters;
} audd_streams_plays_page_options_t;

/** Get one page of plays; audd_streams_plays goes through all of them.
 *  options may be NULL. Caller frees the page, and its plays with it, with
 *  audd_stream_plays_page_free. On an error, *out_page is NULL. */
AUDD_API audd_error_t audd_streams_plays_page(audd_client_t *client,
                                              const audd_streams_plays_page_options_t *options,
                                              audd_stream_plays_page_t **out_page);

AUDD_API void   audd_stream_plays_page_free(audd_stream_plays_page_t *page);
AUDD_API size_t audd_stream_plays_page_count(const audd_stream_plays_page_t *page);
AUDD_API const audd_stream_play_t *audd_stream_plays_page_at(const audd_stream_plays_page_t *page, size_t i);
/** The cursor for the next page. NULL on the last page. Owned by the page. */
AUDD_API const char *audd_stream_plays_page_get_next_cursor(const audd_stream_plays_page_t *page);

/** The ID of the play. It's the same in every request, so you can use it as a
 *  key. Owned by the play. */
AUDD_API const char *audd_stream_play_get_play_id(const audd_stream_play_t *p);
/** When the play started, in seconds since 1970. */
AUDD_API int64_t     audd_stream_play_get_start_time(const audd_stream_play_t *p);
/** What the callback for this play had: the song, the stream and the length.
 *  Read it with the audd_stream_callback_match_* getters. The length is 0 for
 *  streams with callbacks="before". Owned by the play: don't free it. */
AUDD_API const audd_stream_callback_match_t *audd_stream_play_get_match(const audd_stream_play_t *p);
/** Read a field outside the getters by JSON key: the field's raw JSON. NULL
 *  when the play doesn't have it. Owned by the play. */
AUDD_API const char *audd_stream_play_extra(const audd_stream_play_t *p, const char *key);

typedef struct {
    /** NULL and 0: all of your streams, also the ones you've deleted. */
    const int *radio_ids;
    size_t     radio_id_count;
    /** Both are required. The range can be up to 93 days long. */
    int64_t from_time;
    int64_t to_time;
    /** "stream,song,day", "stream,song", "song,day" or "song". NULL:
     *  "stream,song,day". */
    const char *group_by;
    /** The time zone for the days, for example "Europe/Berlin". NULL: "UTC". */
    const char *timezone;
    /** Additional form fields the typed params don't cover, as a
     *  NULL-terminated alternating key/value array. Typed params win on
     *  collision. NULL to send no extras. */
    const char **extra_parameters;
} audd_streams_report_options_t;

/** Get how often each song was played, as rows. Caller frees the report, and
 *  its rows with it, with audd_stream_report_free. On an error, *out_report
 *  is NULL. */
AUDD_API audd_error_t audd_streams_report(audd_client_t *client,
                                          const audd_streams_report_options_t *options,
                                          audd_stream_report_t **out_report);

AUDD_API void   audd_stream_report_free(audd_stream_report_t *report);
AUDD_API size_t audd_stream_report_count(const audd_stream_report_t *report);
AUDD_API const audd_stream_report_row_t *audd_stream_report_at(const audd_stream_report_t *report, size_t i);

/** The stream. 0 if the report isn't grouped by stream. */
AUDD_API int64_t     audd_stream_report_row_get_radio_id(const audd_stream_report_row_t *r);
/** The day, YYYY-MM-DD, in the time zone of the report. "" if the report isn't
 *  grouped by day. */
AUDD_API const char *audd_stream_report_row_get_date(const audd_stream_report_row_t *r);
/* The texts about the song are "" without a value. */
AUDD_API const char *audd_stream_report_row_get_artist(const audd_stream_report_row_t *r);
AUDD_API const char *audd_stream_report_row_get_title(const audd_stream_report_row_t *r);
AUDD_API const char *audd_stream_report_row_get_album(const audd_stream_report_row_t *r);
AUDD_API const char *audd_stream_report_row_get_label(const audd_stream_report_row_t *r);
AUDD_API const char *audd_stream_report_row_get_isrc(const audd_stream_report_row_t *r);
AUDD_API const char *audd_stream_report_row_get_upc(const audd_stream_report_row_t *r);
/** Songs from your custom catalog have audio_id instead of artist/title.
 *  audd_stream_report_row_has_audio_id reports whether a row has it;
 *  audd_stream_report_row_get_audio_id returns it (0 when absent). */
AUDD_API int         audd_stream_report_row_has_audio_id(const audd_stream_report_row_t *r);
AUDD_API int64_t     audd_stream_report_row_get_audio_id(const audd_stream_report_row_t *r);
/** How many plays. */
AUDD_API int         audd_stream_report_row_get_plays(const audd_stream_report_row_t *r);
/** For how long the song was played in all of these plays together, in
 *  seconds. Plays without a length count as 0, for example all plays of
 *  streams with callbacks="before". */
AUDD_API int         audd_stream_report_row_get_play_length(const audd_stream_report_row_t *r);
/** Read a field outside the getters by JSON key: the field's raw JSON. NULL
 *  when the row doesn't have it. Owned by the report. */
AUDD_API const char *audd_stream_report_row_extra(const audd_stream_report_row_t *r, const char *key);

/** Get the same report as a file: format is "csv" or "xlsx" (Excel). Caller
 *  frees the file with audd_stream_report_file_free. On an error, *out_file
 *  is NULL. */
AUDD_API audd_error_t audd_streams_report_file(audd_client_t *client,
                                               const audd_streams_report_options_t *options,
                                               const char *format,
                                               audd_stream_report_file_t **out_file);

AUDD_API void        audd_stream_report_file_free(audd_stream_report_file_t *file);
/** The bytes of the file. They can have zeros in them: use the size. */
AUDD_API const void *audd_stream_report_file_get_data(const audd_stream_report_file_t *file);
AUDD_API size_t      audd_stream_report_file_get_size(const audd_stream_report_file_t *file);
/** A name for the file without folders, for example
 *  "audd-airplay-20261201-20261231.csv". */
AUDD_API const char *audd_stream_report_file_get_filename(const audd_stream_report_file_t *file);

/* ---------------------------------------------------------------------- *
 * Streams: longpoll category derivation (pure function)                    *
 * ---------------------------------------------------------------------- */

/**
 * Derive the 9-char longpoll category for a given API token + radio_id.
 *
 * Pure function, no network call. Useful for sharing categories with
 * browser/widget code without leaking the api_token (run on a server,
 * ship the 9-char category to the frontend).
 *
 * out_category must point to at least 10 bytes (9 hex + NUL).
 */
AUDD_API audd_error_t audd_derive_longpoll_category(const char *api_token,
                                                     int radio_id,
                                                     char *out_category);

/** Convenience wrapper: derives the category for `client`'s current token. */
AUDD_API audd_error_t audd_streams_derive_longpoll_category(const audd_client_t *client,
                                                             int radio_id,
                                                             char *out_category);

/* ---------------------------------------------------------------------- *
 * Streams: longpoll consumer (callback-driven)                             *
 * ---------------------------------------------------------------------- *
 *
 * A longpoll subscription runs on the calling thread and reports through
 * callback functions:
 *
 *   - on_match(match, ud)        - once per recognition event
 *   - on_notification(notif, ud) - once per stream-lifecycle event
 *   - on_error(err, msg, ud)     - once, when the run ends with an error
 *
 * and, optionally, through an on_retry callback set on a handle (see
 * audd_longpoll_set_on_retry).
 *
 * Each poll is GET https://api.audd.io/longpoll/ with the category, the
 * timeout and since_time; it carries no api_token, since the category
 * authorizes it. The server answers with a list of events, a "no events
 * before timeout" response, or an error:
 *
 *   - Events are delivered in order. An event's data is the body a
 *     callback URL receives; an event whose data doesn't parse, or whose
 *     recognition has no songs, is skipped. The next request asks only for
 *     events newer than the newest one.
 *   - A timeout response delivers nothing; its timestamp becomes the next
 *     since_time.
 *   - An error response (for example a timeout outside 1-120) ends the run:
 *     on_error gets AUDD_ERR_INVALID_REQUEST with the server's text, or the
 *     sentinel of the AudD error code it carries.
 *   - A response with nothing new in it (an empty events list, an unknown
 *     shape, an empty or non-JSON body) is followed by a pause that starts
 *     at 1 second and doubles up to 30 seconds.
 *   - Network failures and HTTP 408/429/5xx are retried after the same kind
 *     of pause, reported through on_retry; after 8 in a row, the next one
 *     ends the run through on_error. Other HTTP errors end the run.
 *
 * Closing ends the run with AUDD_OK and without on_error: call
 * audd_longpoll_close on the handle, or audd_client_close on the client,
 * from any thread or from a signal handler. A close interrupts a pause and
 * a waiting request within about a second.
 *
 * The message passed to on_error and on_retry is valid only during the
 * call. Callbacks run on the thread that runs the longpoll.
 *
 * Handles: audd_longpoll_new creates a handle the caller owns, to pass to
 * audd_longpoll_run_with_handle; it stays valid until audd_longpoll_free,
 * so it can be closed at any time, including after the run has returned.
 * audd_longpoll_run instead creates a handle for the length of the run and
 * frees it on return; closing that handle races with the run ending, so
 * prefer a caller-owned handle when another thread or a signal handler
 * closes the subscription.
 */

typedef void (*audd_on_match_fn)(const audd_stream_callback_match_t *match, void *ud);
typedef void (*audd_on_notification_fn)(const audd_stream_callback_notification_t *notif, void *ud);
typedef void (*audd_on_error_fn)(audd_error_t err, const char *message, void *ud);

typedef struct {
    audd_on_match_fn        on_match;
    audd_on_notification_fn on_notification;
    audd_on_error_fn        on_error;
    void                   *user_data;
} audd_longpoll_callbacks_t;

typedef struct {
    /** Server timestamp in milliseconds since the Unix epoch, as carried by
     *  an earlier longpoll response: only newer events are delivered.
     *  0 = start from now. */
    int64_t since_time;
    /** How long, in seconds, the server holds each request open waiting for
     *  events: 1 to 120. 0 or less means 50. */
    int  timeout;
    /** Set to 1 to skip the "callback URL configured?" preflight. A client
     *  without an api_token skips it in any case. */
    int  skip_callback_check;
} audd_longpoll_options_t;

AUDD_API audd_longpoll_options_t audd_longpoll_options_default(void);

/** Create a longpoll handle owned by the caller. NULL on out-of-memory. One
 *  run at a time per handle; once closed, a handle stays closed. */
AUDD_API audd_longpoll_t *audd_longpoll_new(void);

/** Free a handle from audd_longpoll_new. NULL-safe. Not while a run is using
 *  it: close it and wait for the run to return first. */
AUDD_API void audd_longpoll_free(audd_longpoll_t *handle);

/** Report each failure the loop retries (a network error, HTTP 408/429/5xx)
 *  to `on_retry`, with the callbacks' user_data, before the pause. NULL
 *  turns it off. Set it before the run starts. */
AUDD_API void audd_longpoll_set_on_retry(audd_longpoll_t *handle,
                                         audd_on_error_fn on_retry);

/**
 * Block this thread polling `category` for stream events, using a handle
 * from audd_longpoll_new; see the section comment above for what the loop
 * does. Returns AUDD_OK when closed, or the error on_error received.
 *
 * Unless options->skip_callback_check is set or the client has no
 * api_token, the run first checks that the account has a callback URL
 * configured (without one, longpoll never delivers events) and ends with
 * AUDD_ERR_INVALID_REQUEST if it hasn't.
 *
 * options may be NULL. Returns AUDD_ERR_INVALID_ARGUMENT, without calling
 * on_error, when handle, client, category or callbacks is NULL.
 */
AUDD_API audd_error_t audd_longpoll_run_with_handle(audd_longpoll_t *handle,
                                                    audd_client_t *client,
                                                    const char *category,
                                                    const audd_longpoll_options_t *options,
                                                    const audd_longpoll_callbacks_t *callbacks);

/** audd_longpoll_run_with_handle keyed on radio_id: derives the category from
 *  the client's api_token and radio_id. Ends with AUDD_ERR_AUTHENTICATION
 *  (through on_error) when the client has no api_token. */
AUDD_API audd_error_t audd_longpoll_run_by_radio_id_with_handle(audd_longpoll_t *handle,
                                                                audd_client_t *client,
                                                                int radio_id,
                                                                const audd_longpoll_options_t *options,
                                                                const audd_longpoll_callbacks_t *callbacks);

/**
 * audd_longpoll_run_with_handle with a handle that lives for the length of
 * the run. If out_handle is non-NULL, the handle is written to it before
 * the first request, for audd_longpoll_close, and set back to NULL when the
 * run returns; the handle is freed then, so don't use it afterwards.
 */
AUDD_API audd_error_t audd_longpoll_run(audd_client_t *client,
                                         const char *category,
                                         const audd_longpoll_options_t *options,
                                         const audd_longpoll_callbacks_t *callbacks,
                                         audd_longpoll_t **out_handle);

/**
 * One-step variant of audd_longpoll_run keyed on radio_id. Derives the
 * 9-char longpoll category internally from the client's stored api_token
 * + radio_id, then runs the longpoll. The category is not exposed.
 *
 * Use this when you have both the api_token and the radio_id (the common
 * case). Use audd_longpoll_run with a pre-derived category string when
 * the token must stay server-side and only the category travels to a
 * tokenless consumer (browser/widget/embedded).
 *
 * Ends with AUDD_ERR_AUTHENTICATION (through on_error) if the client was
 * constructed without an api_token. Everything else matches
 * audd_longpoll_run.
 */
AUDD_API audd_error_t audd_longpoll_run_by_radio_id(audd_client_t *client,
                                                     int radio_id,
                                                     const audd_longpoll_options_t *options,
                                                     const audd_longpoll_callbacks_t *callbacks,
                                                     audd_longpoll_t **out_handle);

/** Close a longpoll: the run returns AUDD_OK. Idempotent. Safe from any
 *  thread and from a signal handler (it only sets a flag). NULL-safe. */
AUDD_API void audd_longpoll_close(audd_longpoll_t *handle);

/* ---------------------------------------------------------------------- *
 * Custom catalog                                                           *
 * ---------------------------------------------------------------------- *
 *
 * NOT music recognition. Manages the songs in your account's private
 * fingerprint database, so AudD's recognition can identify your own tracks for
 * your account only. Requires custom-catalog access on your token: contact
 * api@audd.io. With this access, audd_recognize searches your catalog instead
 * of our music database.
 *
 * Every function here returns AUDD_ERR_CUSTOM_CATALOG_ACCESS when the token
 * lacks access.
 */

/**
 * Add a song from `source`: an HTTP URL (http:// or https://), which the
 * server downloads, or an existing local file path, which is uploaded.
 *
 * Sent once and never retried automatically: check the error before sending
 * it again (an upload to an audio_id that already holds a song replaces it).
 *
 * Track audio_id <-> song mappings on your side: audd_custom_catalog_list
 * returns the IDs that are in the catalog, and audd_custom_catalog_delete
 * removes a song.
 *
 * The formats and the limits: https://docs.audd.io/upload_audio_endpoint
 */
AUDD_API audd_error_t audd_custom_catalog_add(audd_client_t *client,
                                                int audio_id,
                                                const char *source);

/** Add a song from in-memory bytes; the buffer can be freed once the call
 *  returns. Same retry rule as audd_custom_catalog_add. */

AUDD_API audd_error_t audd_custom_catalog_add_bytes(audd_client_t *client,
                                                     int audio_id,
                                                     const void *data,
                                                     size_t size);

/** The same two functions for an audio_id of any size. */
AUDD_API audd_error_t audd_custom_catalog_add64(audd_client_t *client,
                                                  int64_t audio_id,
                                                  const char *source);
AUDD_API audd_error_t audd_custom_catalog_add_bytes64(audd_client_t *client,
                                                       int64_t audio_id,
                                                       const void *data,
                                                       size_t size);

/** Get all the songs in your catalog, sorted by their audio_id. A song that's
 *  still being added isn't in the list yet. Caller frees the list, and its
 *  songs with it, with audd_catalog_song_list_free. On an error, *out_list is
 *  NULL. */
AUDD_API audd_error_t audd_custom_catalog_list(audd_client_t *client,
                                                 audd_catalog_song_list_t **out_list);

AUDD_API void   audd_catalog_song_list_free(audd_catalog_song_list_t *list);
AUDD_API size_t audd_catalog_song_list_count(const audd_catalog_song_list_t *list);
/** The song at `i`, NULL past the end. Borrowed from the list. */
AUDD_API const audd_catalog_song_t *audd_catalog_song_list_at(const audd_catalog_song_list_t *list, size_t i);

/** 0 when absent, like the length. */
AUDD_API int64_t     audd_catalog_song_get_audio_id(const audd_catalog_song_t *s);
/** How long the song is, in milliseconds. */
AUDD_API int64_t     audd_catalog_song_get_duration_ms(const audd_catalog_song_t *s);
/** The unparsed JSON of any other field, or NULL if there's none. Borrowed from
 *  the list. */
AUDD_API const char *audd_catalog_song_extra(const audd_catalog_song_t *s, const char *key);

/** Remove a song from your catalog. It isn't recognized anymore after that. If
 *  there's no song with this audio_id, that isn't an error. */
AUDD_API audd_error_t audd_custom_catalog_delete(audd_client_t *client, int64_t audio_id);

/* ---------------------------------------------------------------------- *
 * Advanced (lyrics + raw escape hatch)                                     *
 * ---------------------------------------------------------------------- */

AUDD_API audd_error_t audd_advanced_find_lyrics(audd_client_t *client,
                                                 const char *query,
                                                 audd_lyrics_list_t **out_results);

AUDD_API void   audd_lyrics_list_free(audd_lyrics_list_t *list);
AUDD_API size_t audd_lyrics_list_count(const audd_lyrics_list_t *list);
AUDD_API const audd_lyrics_result_t *audd_lyrics_list_at(const audd_lyrics_list_t *list, size_t i);

AUDD_API const char *audd_lyrics_get_artist(const audd_lyrics_result_t *l);
AUDD_API const char *audd_lyrics_get_title(const audd_lyrics_result_t *l);
AUDD_API const char *audd_lyrics_get_lyrics(const audd_lyrics_result_t *l);
AUDD_API int         audd_lyrics_get_song_id(const audd_lyrics_result_t *l);
AUDD_API const char *audd_lyrics_get_media(const audd_lyrics_result_t *l);
AUDD_API const char *audd_lyrics_get_full_title(const audd_lyrics_result_t *l);
AUDD_API int         audd_lyrics_get_artist_id(const audd_lyrics_result_t *l);
AUDD_API const char *audd_lyrics_get_song_link(const audd_lyrics_result_t *l);

/**
 * Escape hatch: hits POST https://api.audd.io/<method>/ with the given
 * form params and returns the raw JSON response body as a heap string.
 * Caller frees with audd_string_free.
 *
 * params is a NULL-terminated array of {key, value} pairs:
 *   const char *params[] = { "q", "song name", "limit", "1", NULL };
 */
AUDD_API audd_error_t audd_advanced_raw_request(audd_client_t *client,
                                                 const char *method,
                                                 const char **params_kv,
                                                 char **out_response);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* AUDD_H */
