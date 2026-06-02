#include "envdiag.h"

#include <stdlib.h>
#include <string.h>

static int parse_format(const char *value, output_format_t *format)
{
    if (streq(value, "text")) {
        *format = OUTPUT_TEXT;
        return 0;
    }
    if (streq(value, "dump")) {
        *format = OUTPUT_DUMP;
        return 0;
    }
    if (streq(value, "shell")) {
        *format = OUTPUT_SHELL;
        return 0;
    }
    if (streq(value, "json")) {
        *format = OUTPUT_JSON;
        return 0;
    }

    return -1;
}

static int option_value(int argc, char **argv, int *index, const char *long_name, const char *short_name, const char **value)
{
    size_t long_len;

    /*
     * Tiny parser bit. getopt eating the child command args is not the vibe.
     */
    if (long_name != NULL && streq(argv[*index], long_name)) {
        if (*index + 1 >= argc) {
            fprintf(stderr, "envdiag: %s requires an argument\n", long_name);
            return -1;
        }
        *value = argv[++(*index)];
        return 0;
    }

    if (short_name != NULL && streq(argv[*index], short_name)) {
        if (*index + 1 >= argc) {
            fprintf(stderr, "envdiag: %s requires an argument\n", short_name);
            return -1;
        }
        *value = argv[++(*index)];
        return 0;
    }

    if (long_name != NULL) {
        long_len = strlen(long_name);
        if (starts_with(argv[*index], long_name) && argv[*index][long_len] == '=') {
            *value = argv[*index] + long_len + 1;
            return 0;
        }
    }

    return 1;
}

void usage(FILE *out)
{
    print_program_title(out);
    fprintf(out, "\n");
    fprintf(out, "Usage: envdiag <command> [options]\n");
    fprintf(out, "\n");
    fprintf(out, "Commands:\n");
    fprintf(out, "  capture     capture the current environment\n");
    fprintf(out, "  doctor      diagnose the current environment\n");
    fprintf(out, "  diff        compare two envdiag dump captures\n");
    fprintf(out, "  explain     explain environment variables\n");
    fprintf(out, "  run         run a command under a chosen environment profile\n");
    fprintf(out, "  sandbox     run a command with native namespaces, Docker, or LXC\n");
    fprintf(out, "  which       resolve commands using PATH\n");
    fprintf(out, "  profiles    list run profiles\n");
    fprintf(out, "  version     print version information\n");
    fprintf(out, "\n");
    fprintf(out, "Use 'envdiag <command> --help' for options on that command.\n");
}

void command_usage(const char *command, FILE *out)
{
    if (streq(command, "capture")) {
        print_program_title(out);
        fprintf(out, "\n");
        fprintf(out, "Usage: envdiag capture [options]\n");
        fprintf(out, "\n");
        fprintf(out, "Options:\n");
        fprintf(out, "  -f, --format text|dump|shell|json   output format (default: text)\n");
        fprintf(out, "  -o, --output FILE                   write output to FILE\n");
        fprintf(out, "      --redact                        redact likely secrets (default)\n");
        fprintf(out, "      --no-redact                     print values exactly as captured\n");
        fprintf(out, "      --diagnostics                   include diagnostics (default)\n");
        fprintf(out, "      --no-diagnostics                omit diagnostics from text/json output\n");
        return;
    }

    if (streq(command, "doctor")) {
        print_program_title(out);
        fprintf(out, "\n");
        fprintf(out, "Usage: envdiag doctor [options] [--] [COMMAND ...]\n");
        fprintf(out, "\n");
        fprintf(out, "Options:\n");
        fprintf(out, "      --json                          write JSON output\n");
        fprintf(out, "      --redact                        redact likely secrets (default)\n");
        fprintf(out, "      --no-redact                     print values exactly as captured in JSON\n");
        fprintf(out, "\n");
        fprintf(out, "When COMMAND is supplied, envdiag also shows how PATH resolves it.\n");
        return;
    }

    if (streq(command, "diff")) {
        print_program_title(out);
        fprintf(out, "\n");
        fprintf(out, "Usage: envdiag diff [options] LEFT.dump RIGHT.dump\n");
        fprintf(out, "\n");
        fprintf(out, "Options:\n");
        fprintf(out, "      --redact                        hide sensitive values in diff output (default)\n");
        fprintf(out, "      --no-redact                     show sensitive values from dump files\n");
        fprintf(out, "\n");
        fprintf(out, "Create dumps with: envdiag capture --format dump -o env.dump\n");
        return;
    }

    if (streq(command, "explain")) {
        print_program_title(out);
        fprintf(out, "\n");
        fprintf(out, "Usage: envdiag explain [options] [VARIABLE ...]\n");
        fprintf(out, "\n");
        fprintf(out, "Options:\n");
        fprintf(out, "      --current                       show current values (default)\n");
        fprintf(out, "      --no-current                    hide current values\n");
        fprintf(out, "      --json                          write JSON output\n");
        fprintf(out, "\n");
        fprintf(out, "Without VARIABLE, envdiag lists variables it knows how to explain.\n");
        return;
    }

    if (streq(command, "run")) {
        print_program_title(out);
        fprintf(out, "\n");
        fprintf(out, "Usage: envdiag run [options] [--] COMMAND [ARG ...]\n");
        fprintf(out, "\n");
        fprintf(out, "Options:\n");
        fprintf(out, "      --profile NAME                  current, clean, login, cron, systemd, minimal, sudo_reset\n");
        fprintf(out, "      --set NAME=VALUE                set or override an environment variable\n");
        fprintf(out, "      --unset NAME                    remove an environment variable\n");
        fprintf(out, "      --chdir DIR                     change directory before executing COMMAND\n");
        fprintf(out, "  -n, --dry-run                       show the command environment without executing\n");
        fprintf(out, "  -p, --print-env                     print the command environment before executing\n");
        fprintf(out, "      --redact                        redact likely secrets when printing (default)\n");
        fprintf(out, "      --no-redact                     print values exactly when printing\n");
        return;
    }

    if (streq(command, "sandbox")) {
        print_program_title(out);
        fprintf(out, "\n");
        fprintf(out, "Usage: envdiag sandbox [options] [--] COMMAND [ARG ...]\n");
        fprintf(out, "\n");
        fprintf(out, "Options:\n");
        fprintf(out, "      --engine auto|native|namespaces|docker|lxc\n");
        fprintf(out, "      --image IMAGE                   Docker image for docker mode\n");
        fprintf(out, "      --container NAME                LXC container for lxc mode\n");
        fprintf(out, "      --profile NAME                  environment profile to build first\n");
        fprintf(out, "      --set NAME=VALUE                set or override an environment variable\n");
        fprintf(out, "      --unset NAME                    remove an environment variable\n");
        fprintf(out, "      --chdir DIR                     change directory before COMMAND\n");
        fprintf(out, "      --no-network                    ask the engine for no network\n");
        fprintf(out, "      --network                       keep network on (default)\n");
        fprintf(out, "  -n, --dry-run                       print the plan without running COMMAND\n");
        fprintf(out, "  -p, --print-env                     print the command environment before running\n");
        fprintf(out, "      --redact                        redact likely secrets when printing (default)\n");
        fprintf(out, "      --no-redact                     print values exactly when printing\n");
        fprintf(out, "\n");
        fprintf(out, "Auto mode picks Docker when --image is set, LXC when --container is set,\n");
        fprintf(out, "and native namespaces otherwise. Native is namespace mode and may need root.\n");
        return;
    }

    if (streq(command, "which")) {
        print_program_title(out);
        fprintf(out, "\n");
        fprintf(out, "Usage: envdiag which [options] COMMAND ...\n");
        fprintf(out, "\n");
        fprintf(out, "Options:\n");
        fprintf(out, "      --profile NAME                  resolve using a generated profile instead of current\n");
        return;
    }

    usage(out);
}

static int capture_main(int argc, char **argv)
{
    capture_options_t options;
    env_set_t set;
    FILE *out = NULL;
    const char *output_path = NULL;
    int i;
    int rc;

    /*
     * Default safe. Someone will paste env output to XDA or Telegram without
     * reading it first.
     */
    options.format = OUTPUT_TEXT;
    options.redact = 1;
    options.include_diagnostics = 1;
    options.out = stdout;

    for (i = 0; i < argc; i++) {
        const char *value = NULL;
        int consumed;

        if (streq(argv[i], "-h") || streq(argv[i], "--help")) {
            command_usage("capture", stdout);
            return 0;
        }

        consumed = option_value(argc, argv, &i, "--format", "-f", &value);
        if (consumed == 0) {
            if (parse_format(value, &options.format) != 0) {
                fprintf(stderr, "envdiag: unknown output format: %s\n", value);
                return 2;
            }
            continue;
        }
        if (consumed < 0)
            return 2;

        consumed = option_value(argc, argv, &i, "--output", "-o", &value);
        if (consumed == 0) {
            output_path = value;
            continue;
        }
        if (consumed < 0)
            return 2;

        if (streq(argv[i], "--redact")) {
            options.redact = 1;
            continue;
        }

        if (streq(argv[i], "--no-redact")) {
            options.redact = 0;
            continue;
        }

        if (streq(argv[i], "--diagnostics")) {
            options.include_diagnostics = 1;
            continue;
        }

        if (streq(argv[i], "--no-diagnostics")) {
            options.include_diagnostics = 0;
            continue;
        }

        fprintf(stderr, "envdiag: unknown capture option: %s\n", argv[i]);
        return 2;
    }

    if (output_path != NULL) {
        out = fopen(output_path, "w");
        if (out == NULL) {
            fprintf(stderr, "envdiag: cannot open %s: %s\n", output_path, strerror(errno));
            return 1;
        }
        options.out = out;
    }

    env_set_init(&set);
    if (env_set_from_environ(&set) != 0) {
        fprintf(stderr, "envdiag: failed to read environment\n");
        if (out != NULL)
            fclose(out);
        env_set_free(&set);
        return 1;
    }

    rc = report_capture(&set, &options) == 0 ? 0 : 1;

    env_set_free(&set);
    if (out != NULL && fclose(out) != 0) {
        fprintf(stderr, "envdiag: cannot close %s: %s\n", output_path, strerror(errno));
        rc = 1;
    }

    return rc;
}

static int doctor_main(int argc, char **argv)
{
    doctor_options_t options;
    env_set_t set;
    diag_list_t diagnostics;
    int i;
    int command_index;
    int rc;

    options.format = OUTPUT_TEXT;
    options.redact = 1;
    options.out = stdout;
    command_index = argc;

    for (i = 0; i < argc; i++) {
        if (streq(argv[i], "-h") || streq(argv[i], "--help")) {
            command_usage("doctor", stdout);
            return 0;
        }

        if (streq(argv[i], "--")) {
            command_index = i + 1;
            break;
        }

        if (streq(argv[i], "--json")) {
            options.format = OUTPUT_JSON;
            continue;
        }

        if (streq(argv[i], "--redact")) {
            options.redact = 1;
            continue;
        }

        if (streq(argv[i], "--no-redact")) {
            options.redact = 0;
            continue;
        }

        if (argv[i][0] == '-') {
            fprintf(stderr, "envdiag: unknown doctor option: %s\n", argv[i]);
            return 2;
        }

        command_index = i;
        break;
    }

    env_set_init(&set);
    diag_list_init(&diagnostics);

    if (env_set_from_environ(&set) != 0) {
        fprintf(stderr, "envdiag: failed to read environment\n");
        env_set_free(&set);
        diag_list_free(&diagnostics);
        return 1;
    }

    diagnostics_build(&set, &diagnostics);
    rc = report_doctor(&set, &diagnostics, &options, argc - command_index, &argv[command_index]) == 0 ? 0 : 1;

    env_set_free(&set);
    diag_list_free(&diagnostics);
    return rc;
}

static int diff_main(int argc, char **argv)
{
    int redact = 1;
    int first_path = 0;
    int i;
    const char *paths[2];
    int path_count;

    path_count = 0;

    for (i = 0; i < argc; i++) {
        if (streq(argv[i], "-h") || streq(argv[i], "--help")) {
            command_usage("diff", stdout);
            return 0;
        }

        if (streq(argv[i], "--redact")) {
            redact = 1;
            first_path++;
            continue;
        }

        if (streq(argv[i], "--no-redact")) {
            redact = 0;
            first_path++;
            continue;
        }

        if (argv[i][0] == '-') {
            fprintf(stderr, "envdiag: unknown diff option: %s\n", argv[i]);
            return 2;
        }

        break;
    }

    (void)first_path;

    for (; i < argc; i++) {
        if (path_count >= 2) {
            fprintf(stderr, "envdiag: diff accepts exactly two dump files\n");
            return 2;
        }
        paths[path_count++] = argv[i];
    }

    if (path_count != 2) {
        fprintf(stderr, "envdiag: diff requires two dump files\n");
        command_usage("diff", stderr);
        return 2;
    }

    return report_diff_files(paths[0], paths[1], redact, stdout);
}

static int which_main(int argc, char **argv)
{
    env_set_t set;
    const char *profile = "current";
    char *error = NULL;
    int i;
    int command_index;
    int rc;

    command_index = argc;

    for (i = 0; i < argc; i++) {
        const char *value = NULL;
        int consumed;

        if (streq(argv[i], "-h") || streq(argv[i], "--help")) {
            command_usage("which", stdout);
            return 0;
        }

        consumed = option_value(argc, argv, &i, "--profile", NULL, &value);
        if (consumed == 0) {
            profile = value;
            continue;
        }
        if (consumed < 0)
            return 2;

        if (argv[i][0] == '-') {
            fprintf(stderr, "envdiag: unknown which option: %s\n", argv[i]);
            return 2;
        }

        command_index = i;
        break;
    }

    if (command_index >= argc) {
        fprintf(stderr, "envdiag: which requires at least one command\n");
        command_usage("which", stderr);
        return 2;
    }

    env_set_init(&set);
    if (profile_build_env(profile, &set, &error) != 0) {
        fprintf(stderr, "envdiag: %s\n", error == NULL ? "failed to build profile" : error);
        free(error);
        env_set_free(&set);
        return 2;
    }

    fprintf(stdout, "Command lookup using profile '%s'\n", profile);
    rc = 0;
    for (i = command_index; i < argc; i++) {
        if (command_resolve_report(&set, argv[i], stdout) != 0)
            rc = 1;
    }

    env_set_free(&set);
    return rc;
}

int main(int argc, char **argv)
{
    const char *command;

    if (argc < 2) {
        usage(stderr);
        return 2;
    }

    command = argv[1];

    if (streq(command, "-h") || streq(command, "--help") || streq(command, "help")) {
        if (argc >= 3)
            command_usage(argv[2], stdout);
        else
            usage(stdout);
        return 0;
    }

    if (streq(command, "-V") || streq(command, "--version") || streq(command, "version")) {
        print_program_title(stdout);
        return 0;
    }

    if (streq(command, "capture"))
        return capture_main(argc - 2, &argv[2]);

    if (streq(command, "doctor"))
        return doctor_main(argc - 2, &argv[2]);

    if (streq(command, "diff"))
        return diff_main(argc - 2, &argv[2]);

    if (streq(command, "explain"))
        return explain_main(argc - 2, &argv[2]);

    if (streq(command, "run"))
        return run_main(argc - 2, &argv[2]);

    if (streq(command, "sandbox"))
        return sandbox_main(argc - 2, &argv[2]);

    if (streq(command, "which"))
        return which_main(argc - 2, &argv[2]);

    if (streq(command, "profiles")) {
        print_profiles(stdout);
        return 0;
    }

    fprintf(stderr, "envdiag: unknown command: %s\n", command);
    usage(stderr);
    return 2;
}
