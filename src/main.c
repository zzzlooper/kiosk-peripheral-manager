#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "app.h"

static void print_usage(const char *program)
{
    fprintf(stderr, "Usage: %s -c <config-path>\n", program);
}

int main(int argc, char **argv)
{
    app_t app;
    const char *config_path = "config/kiosk.conf";
    int option;

    signal(SIGPIPE, SIG_IGN);

    while ((option = getopt(argc, argv, "c:h")) != -1) {
        switch (option) {
        case 'c':
            config_path = optarg;
            break;
        case 'h':
        default:
            print_usage(argv[0]);
            return EXIT_FAILURE;
        }
    }

    if (app_init(&app, config_path) != 0) {
        fprintf(stderr, "failed to initialize app: %s\n", strerror(errno));
        return EXIT_FAILURE;
    }

    if (app_run(&app) != 0) {
        fprintf(stderr, "app exited with failure: %s\n", strerror(errno));
        app_destroy(&app);
        return EXIT_FAILURE;
    }

    app_destroy(&app);
    return EXIT_SUCCESS;
}
