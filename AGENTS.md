# AGENTS.md

This repository is the official C SDK for the AudD music recognition API: a C99 library (`audd`) built with CMake and linked against libcurl. It wraps the HTTP API (`https://api.audd.io/`, `https://enterprise.audd.io/`): recognition, enterprise recognition of long files, streams and longpoll, custom catalog uploads. Projects consume it with CMake `FetchContent` at a release tag, or build and install it.

## Layout

- `include/audd.h`: the whole public API; `include/audd_version.h`: `AUDD_VERSION`
- `src/audd_*.c`: the implementation (`audd_client.c`, `audd_recognition.c`, `audd_enterprise.c`, `audd_streams.c`, `audd_history.c` (stored plays and airplay reports), `audd_longpoll.c`, `audd_custom_catalog.c`, `audd_http.c`, `audd_json.c`, `audd_error.c`, `audd_alloc.c`, ...); `src/audd_internal.h`: internal declarations; `src/audd_platform.c`: what differs between POSIX systems and Windows (locks, waiting, opening files)
- `vendor/cJSON/`: the vendored JSON parser. `audd_names.h` gives its functions names of their own, so that a program can link another cJSON next to the SDK; `cJSON.h` has one added line that includes it. When you update cJSON, keep that line and add the new functions to `audd_names.h`
- `tests/`: Unity tests (`tests/vendor/unity/`), HTTP served by `tests/mock_http_server.h`, data in `tests/fixtures/`; `tests/test_platform.h`: sockets, threads and files for the tests, also on Windows; `tests/consumer/`: a project that uses the SDK as the README describes it
- `examples/`: example programs (built with `-DAUDD_BUILD_EXAMPLES=ON`)
- `CMakeLists.txt`: options `AUDD_BUILD_TESTS`, `AUDD_BUILD_EXAMPLES` (both OFF by default), `AUDD_BUILD_SHARED`, `AUDD_BUILD_STATIC`; `audd.pc.in`: the pkg-config template

## Commands

What CI runs (`.github/workflows/ci.yml`). Dependencies on Ubuntu:

```sh
sudo apt-get update
sudo apt-get install -y libcurl4-openssl-dev cmake
```

Build and test (gcc on Ubuntu; on macOS CI uses the system's libcurl; on Windows it uses `vcpkg install curl` and adds `-DCMAKE_TOOLCHAIN_FILE=C:/vcpkg/scripts/buildsystems/vcpkg.cmake`):

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DAUDD_BUILD_EXAMPLES=ON -DAUDD_BUILD_TESTS=ON
cmake --build build -j
ctest --test-dir build --output-on-failure
```

The tests under the address and undefined-behavior sanitizers (a separate CI job):

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer" -DAUDD_BUILD_TESTS=ON
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Strict C99 build (a separate CI job; build only):

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_STANDARD=99 -DCMAKE_C_STANDARD_REQUIRED=ON -DCMAKE_C_EXTENSIONS=OFF -DCMAKE_C_FLAGS="-Werror=implicit-function-declaration"
cmake --build build -j
```

## Tests and the live API

- Tests must not call the live API. Serve responses from `tests/mock_http_server.h`, as the existing tests do. The example programs do call the live API when you run them.
- Never put a real API token in code, tests, fixtures or docs. Use `your-api-token`.

## Conventions a change must keep

- Code must build as strict C99 with no compiler extensions and no implicit function declarations, on gcc, clang and Microsoft's compiler. What isn't ISO C belongs into `src/audd_platform.c`.
- Public headers are plain ASCII: Microsoft's compiler reads them in the system's code page. A `long` has 32 bits on Windows: times in milliseconds are `int64_t`.
- Parsing never fails on a missing or wrong-typed field: a convertible scalar is coerced, anything else degrades to the caller's default (`NULL` for strings, `-1.0` for unknown offsets). Errors come only from `status: error` responses, undecodable JSON, transport failures and invalid caller input. `tests/test_scalar_coercion.c` covers this; extend it when you add a field.
- `audd_recognize` returns `AUDD_OK` with a `NULL` result when the request succeeded and no song matched.
- Every object the API hands out has a matching `audd_*_free`; coerced strings follow the same ownership rules as native ones. Allocate with `audd_malloc` / `audd_realloc` / `audd_free` (`src/audd_alloc.c`), never raw `malloc`, so a caller's `audd_set_allocator` covers every allocation.
- Every global name in the static library begins with `audd_`, the vendored parser's too (a CI step checks it); macros and enum values begin with `AUDD_`. In prose and comments the brand is `AudD`, never `Audd`.
- Fields outside the typed surface stay reachable through the `*_extra(obj, "key")` accessors; `extra_parameters` on the options structs sends form fields the typed options don't cover.
- Every call that returns an error, except for a `client` that is `NULL`, leaves its message with the client: `audd_client_fail`, `AUDD_FAIL_NULL`, `AUDD_FAIL_MEMORY` (`src/audd_internal.h`). `tests/test_argument_errors.c` covers wrong arguments; extend it when you add a function.
- Recognition is retried only when no connection could be made and after a 5xx, and custom catalog uploads are never retried automatically.
- README.md is the full reference. Update it when the public API changes.
- The version is `AUDD_VERSION` in `include/audd_version.h` and `VERSION` in `CMakeLists.txt`; consumers pin release tags such as `v1.5.20`. Don't tag unless asked.

## Using this SDK in another project

From the README (CMake):

```cmake
include(FetchContent)
FetchContent_Declare(audd
    GIT_REPOSITORY https://github.com/AudDMusic/audd-c.git
    GIT_TAG        v1.5.20
)
FetchContent_MakeAvailable(audd)

target_link_libraries(your_app PRIVATE audd)
```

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

- Passing `NULL` as the token makes the SDK read `AUDD_API_TOKEN`. Get a token at https://dashboard.audd.io.
- For long files (full songs, videos, broadcasts, DJ sets) use the enterprise endpoint. It counts one request per 12 seconds of audio, so always set `limit` while developing (from the README):

  ```c
  audd_enterprise_options_t opts = audd_enterprise_options_default();
  opts.limit = 1;
  audd_enterprise_result_t *r = NULL;
  audd_recognize_enterprise(client, "/long/file.mp3", &opts, &r);
  ```

- Full docs: https://docs.audd.io/sdks/c (markdown: https://docs.audd.io/sdks/c.md). Guide for agents adding AudD to a project: https://docs.audd.io/AGENTS.md
