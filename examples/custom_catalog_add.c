/* custom_catalog_add.c — fingerprint a track and store it in the private
 * catalog so AudD's recognition can later identify it for *your account*.
 *
 * NOT a recognition call. For recognition use recognize_url / recognize_file.
 *
 * Run:
 *   ./custom_catalog_add <audio_id> <file-or-url>
 *
 * The upload is sent once and never retried automatically: on an error,
 * check it before running again (an upload to an audio_id that already
 * holds a song replaces it).
 */
#include <audd.h>

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: %s <audio_id> <file-or-url>\n", argv[0]);
        return 2;
    }
    long long audio_id = atoll(argv[1]);
    const char *source = argv[2];

    audd_client_t *client = audd_client_new(NULL, NULL);
    if (client == NULL) return 1;

    audd_error_t e = audd_custom_catalog_add64(client, audio_id, source);
    if (e != AUDD_OK) {
        fprintf(stderr, "%s\n", audd_last_error_message(client));
        audd_client_free(client);
        return 1;
    }
    printf("ok: %s stored under audio_id=%lld\n", source, audio_id);
    audd_client_free(client);
    return 0;
}
