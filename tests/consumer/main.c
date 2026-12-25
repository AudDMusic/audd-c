/* Prints the SDK's version, and that a file that doesn't exist is refused.
 * Nothing is sent. */
#ifdef _WIN32
#include <windows.h>
#endif

#include <audd.h>
#include <stdio.h>

int main(void)
{
    audd_recognition_t *r = NULL;
    audd_client_t *client = audd_client_new("your-api-token", NULL);
    audd_error_t e = audd_recognize(client, "no such file.mp3", NULL, &r);
    audd_client_free(client);
    if (e != AUDD_ERR_INVALID_ARGUMENT) return 1;
    printf("audd %s\n", audd_version());
    return 0;
}
