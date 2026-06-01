#include "envdiag.h"

#include <pwd.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define PATH_FULL "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"
#define PATH_USER "/usr/local/bin:/usr/bin:/bin"
#define PATH_CRON "/usr/bin:/bin"

/*
 * Fake just enough launcher env to repro the bug. Do not touch the real unit
 * or cron job until we know what changed.
 */

static const char *default_path_for_uid(void)
{
    if (getuid() == 0)
        return PATH_FULL;
    return PATH_USER;
}

static const char *passwd_home(struct passwd *pw)
{
    if (pw != NULL && pw->pw_dir != NULL && pw->pw_dir[0] != '\0')
        return pw->pw_dir;
    return "/";
}

static const char *passwd_user(struct passwd *pw)
{
    if (pw != NULL && pw->pw_name != NULL && pw->pw_name[0] != '\0')
        return pw->pw_name;
    return "unknown";
}

static const char *passwd_shell(struct passwd *pw)
{
    if (pw != NULL && pw->pw_shell != NULL && pw->pw_shell[0] != '\0')
        return pw->pw_shell;
    return "/bin/sh";
}

static void add_current_if_set(env_set_t *set, const char *name)
{
    const char *value;

    value = getenv(name);
    if (value != NULL)
        env_set_add(set, name, value, env_name_is_sensitive(name), 0);
}

static void add_locale_from_current(env_set_t *set)
{
    static const char *locale_vars[] = {
        "LANG",
        "LANGUAGE",
        "LC_ALL",
        "LC_COLLATE",
        "LC_CTYPE",
        "LC_MESSAGES",
        "LC_MONETARY",
        "LC_NUMERIC",
        "LC_TIME",
        NULL
    };
    size_t i;
    int saw_locale;

    saw_locale = 0;
    for (i = 0; locale_vars[i] != NULL; i++) {
        const char *value = getenv(locale_vars[i]);

        if (value != NULL) {
            env_set_add(set, locale_vars[i], value, 0, 0);
            saw_locale = 1;
        }
    }

    if (!saw_locale)
        env_set_add(set, "LANG", "C.UTF-8", 0, 0);
}

static void add_basic_identity(env_set_t *set, struct passwd *pw, int include_shell)
{
    env_set_add(set, "HOME", passwd_home(pw), 0, 0);
    env_set_add(set, "USER", passwd_user(pw), 0, 0);
    env_set_add(set, "LOGNAME", passwd_user(pw), 0, 0);

    if (include_shell)
        env_set_add(set, "SHELL", passwd_shell(pw), 0, 0);
}

static int build_current(env_set_t *set)
{
    return env_set_from_environ(set);
}

static int build_clean(env_set_t *set)
{
    struct passwd *pw;

    pw = getpwuid(getuid());
    add_basic_identity(set, pw, 1);
    env_set_add(set, "PATH", default_path_for_uid(), 0, 0);
    add_locale_from_current(set);
    add_current_if_set(set, "TERM");

    return 0;
}

static int build_login(env_set_t *set)
{
    struct passwd *pw;

    pw = getpwuid(getuid());
    add_basic_identity(set, pw, 1);
    env_set_add(set, "PATH", default_path_for_uid(), 0, 0);
    add_locale_from_current(set);
    add_current_if_set(set, "TERM");
    add_current_if_set(set, "COLORTERM");
    add_current_if_set(set, "SSH_AUTH_SOCK");
    add_current_if_set(set, "SSH_CONNECTION");
    add_current_if_set(set, "DISPLAY");
    add_current_if_set(set, "WAYLAND_DISPLAY");
    add_current_if_set(set, "XDG_RUNTIME_DIR");
    add_current_if_set(set, "DBUS_SESSION_BUS_ADDRESS");

    return 0;
}

static int build_cron(env_set_t *set)
{
    struct passwd *pw;

    pw = getpwuid(getuid());
    env_set_add(set, "SHELL", "/bin/sh", 0, 0);
    env_set_add(set, "HOME", passwd_home(pw), 0, 0);
    env_set_add(set, "LOGNAME", passwd_user(pw), 0, 0);
    env_set_add(set, "USER", passwd_user(pw), 0, 0);
    env_set_add(set, "PATH", PATH_CRON, 0, 0);

    return 0;
}

static int build_systemd(env_set_t *set)
{
    struct passwd *pw;

    pw = getpwuid(getuid());
    add_basic_identity(set, pw, 0);
    env_set_add(set, "PATH", PATH_FULL, 0, 0);
    add_locale_from_current(set);
    add_current_if_set(set, "INVOCATION_ID");
    add_current_if_set(set, "JOURNAL_STREAM");
    add_current_if_set(set, "SYSTEMD_EXEC_PID");

    return 0;
}

static int build_minimal(env_set_t *set)
{
    env_set_add(set, "PATH", PATH_CRON, 0, 0);
    env_set_add(set, "LANG", "C.UTF-8", 0, 0);
    return 0;
}

static int build_sudo_reset(env_set_t *set)
{
    struct passwd *pw;

    pw = getpwuid(getuid());
    add_basic_identity(set, pw, 0);
    env_set_add(set, "PATH", PATH_FULL, 0, 0);
    add_locale_from_current(set);
    add_current_if_set(set, "TERM");
    add_current_if_set(set, "SUDO_USER");
    add_current_if_set(set, "SUDO_UID");
    add_current_if_set(set, "SUDO_GID");
    add_current_if_set(set, "MAIL");

    return 0;
}

int profile_build_env(const char *profile, env_set_t *set, char **error)
{
    if (profile == NULL || profile[0] == '\0')
        profile = "current";

    if (streq(profile, "current"))
        return build_current(set);
    if (streq(profile, "clean"))
        return build_clean(set);
    if (streq(profile, "login"))
        return build_login(set);
    if (streq(profile, "cron"))
        return build_cron(set);
    if (streq(profile, "systemd") || streq(profile, "systemd-service"))
        return build_systemd(set);
    if (streq(profile, "minimal"))
        return build_minimal(set);
    if (streq(profile, "sudo") || streq(profile, "sudo_reset") || streq(profile, "sudo-reset"))
        return build_sudo_reset(set);

    if (error != NULL)
        xasprintf(error, "unknown profile '%s'", profile);

    return -1;
}

void print_profiles(FILE *out)
{
    fprintf(out, "Profiles\n");
    fprintf(out, "  current         copy the current process environment\n");
    fprintf(out, "  clean           login style basics: HOME, USER, LOGNAME, SHELL, PATH, locale, TERM\n");
    fprintf(out, "  login           clean plus common desktop and SSH session variables when present\n");
    fprintf(out, "  cron            cron style: SHELL=/bin/sh, HOME, LOGNAME, USER, PATH=/usr/bin:/bin\n");
    fprintf(out, "  systemd         service style identity, PATH, locale, and inherited systemd markers\n");
    fprintf(out, "  minimal         only PATH=/usr/bin:/bin and LANG=C.UTF-8\n");
    fprintf(out, "  sudo_reset      sudo env_reset style, secure PATH, preserved TERM and locale\n");
}

static void run_options_init(run_options_t *options)
{
    options->profile = "current";
    options->chdir_path = NULL;
    options->dry_run = 0;
    options->print_env = 0;
    options->redact = 1;
    string_list_init(&options->set_vars);
    string_list_init(&options->unset_vars);
}

static void run_options_free(run_options_t *options)
{
    string_list_free(&options->set_vars);
    string_list_free(&options->unset_vars);
}

static int consume_value_arg(int argc, char **argv, int *index, const char *option, const char **value)
{
    size_t option_len;

    option_len = strlen(option);

    if (streq(argv[*index], option)) {
        if (*index + 1 >= argc) {
            fprintf(stderr, "envdiag: %s requires an argument\n", option);
            return -1;
        }
        *value = argv[++(*index)];
        return 0;
    }

    if (starts_with(argv[*index], option) && argv[*index][option_len] == '=') {
        *value = argv[*index] + option_len + 1;
        return 0;
    }

    return 1;
}

static int apply_set_unset_options(env_set_t *set, const run_options_t *options)
{
    size_t i;

    for (i = 0; i < options->unset_vars.len; i++) {
        const char *name = options->unset_vars.items[i];

        if (!valid_env_name(name)) {
            fprintf(stderr, "envdiag: invalid environment name for --unset: %s\n", name);
            return -1;
        }

        env_set_remove(set, name);
    }

    for (i = 0; i < options->set_vars.len; i++) {
        char *name = NULL;
        char *value = NULL;

        if (split_key_value(options->set_vars.items[i], &name, &value) != 0) {
            fprintf(stderr, "envdiag: --set requires NAME=VALUE with a valid environment name: %s\n", options->set_vars.items[i]);
            return -1;
        }

        env_set_add(set, name, value, env_name_is_sensitive(name), 0);
        free(name);
        free(value);
    }

    return 0;
}

static void print_command_for_humans(char **argv, FILE *out)
{
    int i;

    for (i = 0; argv[i] != NULL; i++) {
        char *quoted = shell_quote(argv[i]);

        if (i > 0)
            fputc(' ', out);
        fputs(quoted, out);
        free(quoted);
    }
}

static char **build_shell_script_argv(const char *script, char **argv)
{
    int argc;
    int i;
    char **new_argv;

    for (argc = 0; argv[argc] != NULL; argc++)
        ;

    new_argv = xcalloc((size_t)argc + 3, sizeof(new_argv[0]));
    new_argv[0] = xstrdup("/bin/sh");
    new_argv[1] = xstrdup(script);

    for (i = 1; i < argc; i++)
        new_argv[i + 1] = xstrdup(argv[i]);

    new_argv[argc + 1] = NULL;
    return new_argv;
}

static void free_argv_copy(char **argv)
{
    int i;

    if (argv == NULL)
        return;

    for (i = 0; argv[i] != NULL; i++)
        free(argv[i]);
    free(argv);
}

static void exec_candidate(const char *path, char **argv, char **envp)
{
    execve(path, argv, envp);

    /*
     * No shebang scripts still exist because of course. Shells run them with
     * /bin/sh, so match that instead of being extra.
     */
    if (errno == ENOEXEC) {
        char **script_argv = build_shell_script_argv(path, argv);

        execve("/bin/sh", script_argv, envp);
        free_argv_copy(script_argv);
    }
}

static int execute_with_environment(const env_set_t *set, char **argv)
{
    char **envp;
    const char *path;
    const char *command;
    int saw_eacces;
    int saw_enoexec;

    command = argv[0];
    envp = env_set_to_environ(set);

    if (contains_char(command, '/')) {
        exec_candidate(command, argv, envp);
        fprintf(stderr, "envdiag: cannot execute %s: %s\n", command, strerror(errno));
        envp_free(envp);
        return errno == ENOENT ? 127 : 126;
    }

    path = env_set_get(set, "PATH");
    if (path == NULL || path[0] == '\0') {
        fprintf(stderr, "envdiag: command not found because PATH is unset or empty: %s\n", command);
        envp_free(envp);
        return 127;
    }

    saw_eacces = 0;
    saw_enoexec = 0;

    {
        const char *start = path;
        const char *p;

        for (;;) {
            char *segment;
            char *candidate;
            size_t len;
            int saved_errno;

            p = strchr(start, ':');
            len = p == NULL ? strlen(start) : (size_t)(p - start);
            segment = xstrndup(start, len);

            if (segment[0] == '\0')
                xasprintf(&candidate, "./%s", command);
            else
                xasprintf(&candidate, "%s/%s", segment, command);

            exec_candidate(candidate, argv, envp);
            saved_errno = errno;

            if (saved_errno == EACCES)
                saw_eacces = 1;
            else if (saved_errno == ENOEXEC)
                saw_enoexec = 1;
            else if (saved_errno != ENOENT && saved_errno != ENOTDIR) {
                fprintf(stderr, "envdiag: cannot execute %s: %s\n", candidate, strerror(saved_errno));
                free(segment);
                free(candidate);
                envp_free(envp);
                return 126;
            }

            free(segment);
            free(candidate);

            if (p == NULL)
                break;
            start = p + 1;
        }
    }

    if (saw_eacces) {
        fprintf(stderr, "envdiag: command found but not executable: %s\n", command);
        envp_free(envp);
        return 126;
    }

    if (saw_enoexec) {
        fprintf(stderr, "envdiag: command found but could not be executed as a script: %s\n", command);
        envp_free(envp);
        return 126;
    }

    fprintf(stderr, "envdiag: command not found: %s\n", command);
    envp_free(envp);
    return 127;
}

static int parse_run_options(int argc, char **argv, run_options_t *options, int *command_index)
{
    int i;

    /*
     * Hand rolled so child flags stay child flags. Simple and less cursed.
     */
    for (i = 0; i < argc; i++) {
        const char *value = NULL;
        int consumed;

        if (streq(argv[i], "--")) {
            *command_index = i + 1;
            return 0;
        }

        if (streq(argv[i], "-h") || streq(argv[i], "--help")) {
            command_usage("run", stdout);
            return 1;
        }

        consumed = consume_value_arg(argc, argv, &i, "--profile", &value);
        if (consumed == 0) {
            options->profile = value;
            continue;
        }
        if (consumed < 0)
            return -1;

        consumed = consume_value_arg(argc, argv, &i, "--set", &value);
        if (consumed == 0) {
            string_list_append(&options->set_vars, value);
            continue;
        }
        if (consumed < 0)
            return -1;

        consumed = consume_value_arg(argc, argv, &i, "--unset", &value);
        if (consumed == 0) {
            string_list_append(&options->unset_vars, value);
            continue;
        }
        if (consumed < 0)
            return -1;

        consumed = consume_value_arg(argc, argv, &i, "--chdir", &value);
        if (consumed == 0) {
            options->chdir_path = value;
            continue;
        }
        if (consumed < 0)
            return -1;

        if (streq(argv[i], "--dry-run") || streq(argv[i], "-n")) {
            options->dry_run = 1;
            continue;
        }

        if (streq(argv[i], "--print-env") || streq(argv[i], "-p")) {
            options->print_env = 1;
            continue;
        }

        if (streq(argv[i], "--redact")) {
            options->redact = 1;
            continue;
        }

        if (streq(argv[i], "--no-redact")) {
            options->redact = 0;
            continue;
        }

        if (argv[i][0] == '-') {
            fprintf(stderr, "envdiag: unknown run option: %s\n", argv[i]);
            return -1;
        }

        *command_index = i;
        return 0;
    }

    *command_index = argc;
    return 0;
}

int run_main(int argc, char **argv)
{
    run_options_t options;
    env_set_t set;
    char *error = NULL;
    int command_index;
    int parse_rc;
    int rc;

    run_options_init(&options);
    env_set_init(&set);

    parse_rc = parse_run_options(argc, argv, &options, &command_index);
    if (parse_rc > 0) {
        run_options_free(&options);
        env_set_free(&set);
        return 0;
    }
    if (parse_rc < 0) {
        run_options_free(&options);
        env_set_free(&set);
        return 2;
    }

    if (command_index >= argc) {
        fprintf(stderr, "envdiag: run requires a command\n");
        command_usage("run", stderr);
        run_options_free(&options);
        env_set_free(&set);
        return 2;
    }

    if (profile_build_env(options.profile, &set, &error) != 0) {
        fprintf(stderr, "envdiag: %s\n", error == NULL ? "failed to build profile" : error);
        free(error);
        run_options_free(&options);
        env_set_free(&set);
        return 2;
    }

    if (apply_set_unset_options(&set, &options) != 0) {
        run_options_free(&options);
        env_set_free(&set);
        return 2;
    }

    env_set_sort(&set);

    if (options.dry_run || options.print_env) {
        fprintf(stdout, "envdiag run\n");
        fprintf(stdout, "===========\n\n");
        fprintf(stdout, "profile: %s\n", options.profile);
        if (options.chdir_path != NULL)
            fprintf(stdout, "chdir: %s\n", options.chdir_path);
        fprintf(stdout, "command: ");
        print_command_for_humans(&argv[command_index], stdout);
        fprintf(stdout, "\n\n");
        print_env_text(&set, options.redact, stdout);
    }

    if (options.dry_run) {
        run_options_free(&options);
        env_set_free(&set);
        return 0;
    }

    if (options.chdir_path != NULL && chdir(options.chdir_path) != 0) {
        fprintf(stderr, "envdiag: cannot chdir to %s: %s\n", options.chdir_path, strerror(errno));
        run_options_free(&options);
        env_set_free(&set);
        return 126;
    }

    rc = execute_with_environment(&set, &argv[command_index]);

    run_options_free(&options);
    env_set_free(&set);

    return rc;
}
