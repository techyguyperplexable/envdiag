#include "envdiag.h"

#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/wait.h>
#include <unistd.h>

static const char *sandbox_engine_name(sandbox_engine_t engine)
{
    switch (engine) {
    case SANDBOX_ENGINE_AUTO:
        return "auto";
    case SANDBOX_ENGINE_NATIVE:
        return "native";
    case SANDBOX_ENGINE_DOCKER:
        return "docker";
    case SANDBOX_ENGINE_LXC:
        return "lxc";
    }

    return "unknown";
}

static int parse_engine(const char *value, sandbox_engine_t *engine)
{
    if (streq(value, "auto")) {
        *engine = SANDBOX_ENGINE_AUTO;
        return 0;
    }
    if (streq(value, "native") || streq(value, "namespaces")) {
        *engine = SANDBOX_ENGINE_NATIVE;
        return 0;
    }
    if (streq(value, "docker")) {
        *engine = SANDBOX_ENGINE_DOCKER;
        return 0;
    }
    if (streq(value, "lxc")) {
        *engine = SANDBOX_ENGINE_LXC;
        return 0;
    }

    return -1;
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

static void sandbox_options_init(sandbox_options_t *options)
{
    options->engine = SANDBOX_ENGINE_AUTO;
    options->image = NULL;
    options->container = NULL;
    options->profile = "minimal";
    options->chdir_path = NULL;
    options->no_network = 0;
    options->dry_run = 0;
    options->print_env = 0;
    options->redact = 1;
    string_list_init(&options->set_vars);
    string_list_init(&options->unset_vars);
}

static void sandbox_options_free(sandbox_options_t *options)
{
    string_list_free(&options->set_vars);
    string_list_free(&options->unset_vars);
}

static int apply_set_unset_options(env_set_t *set, const sandbox_options_t *options)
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
            fprintf(stderr, "envdiag: --set wants NAME=VALUE with a sane env name: %s\n", options->set_vars.items[i]);
            return -1;
        }

        env_set_add(set, name, value, env_name_is_sensitive(name), 0);
        free(name);
        free(value);
    }

    return 0;
}

static sandbox_engine_t pick_engine(const sandbox_options_t *options)
{
    if (options->engine != SANDBOX_ENGINE_AUTO)
        return options->engine;

    if (options->image != NULL)
        return SANDBOX_ENGINE_DOCKER;

    if (options->container != NULL)
        return SANDBOX_ENGINE_LXC;

    return SANDBOX_ENGINE_NATIVE;
}

static int argv_len(char **argv)
{
    int len;

    for (len = 0; argv[len] != NULL; len++)
        ;

    return len;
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

static int wait_for_child(pid_t pid)
{
    int status;

    if (waitpid(pid, &status, 0) < 0) {
        fprintf(stderr, "envdiag: waitpid failed: %s\n", strerror(errno));
        return 125;
    }

    if (WIFEXITED(status))
        return WEXITSTATUS(status);

    if (WIFSIGNALED(status))
        return 128 + WTERMSIG(status);

    return 125;
}

static int run_native_sandbox(const sandbox_options_t *options, const env_set_t *set, char **command_argv)
{
    pid_t pid;
    int flags;

    flags = CLONE_NEWNS | CLONE_NEWIPC | CLONE_NEWUTS;
    if (options->no_network)
        flags |= CLONE_NEWNET;

    pid = fork();
    if (pid < 0) {
        fprintf(stderr, "envdiag: fork failed: %s\n", strerror(errno));
        return 125;
    }

    if (pid == 0) {
        if (unshare(flags) != 0) {
            fprintf(stderr, "envdiag: native sandbox failed: %s\n", strerror(errno));
            _exit(125);
        }

        /*
         * Make mounts private to prevent a boom, aka child side mount changes
         * leaking back onto the real box.
         */
        if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) != 0) {
            fprintf(stderr, "envdiag: mount namespace setup failed: %s\n", strerror(errno));
            _exit(125);
        }

        if (sethostname("envdiag", 7) != 0) {
            fprintf(stderr, "envdiag: sethostname failed: %s\n", strerror(errno));
            _exit(125);
        }

        if (options->chdir_path != NULL && chdir(options->chdir_path) != 0) {
            fprintf(stderr, "envdiag: cannot chdir to %s: %s\n", options->chdir_path, strerror(errno));
            _exit(126);
        }

        _exit(execute_with_environment(set, command_argv));
    }

    return wait_for_child(pid);
}

static void append_env_args(char **argv, size_t *pos, const env_set_t *set, const char *flag)
{
    size_t i;

    for (i = 0; i < set->len; i++) {
        char *pair = NULL;

        xasprintf(&pair, "%s=%s", set->entries[i].name, set->entries[i].value);
        if (flag != NULL)
            argv[(*pos)++] = xstrdup(flag);
        argv[(*pos)++] = pair;
    }
}

static void free_exec_argv(char **argv)
{
    size_t i;

    if (argv == NULL)
        return;

    for (i = 0; argv[i] != NULL; i++)
        free(argv[i]);
    free(argv);
}

static int exec_external(char **argv)
{
    pid_t pid;

    pid = fork();
    if (pid < 0) {
        fprintf(stderr, "envdiag: fork failed: %s\n", strerror(errno));
        return 125;
    }

    if (pid == 0) {
        execvp(argv[0], argv);
        fprintf(stderr, "envdiag: cannot execute %s: %s\n", argv[0], strerror(errno));
        _exit(errno == ENOENT ? 127 : 126);
    }

    return wait_for_child(pid);
}

static int run_docker_sandbox(const sandbox_options_t *options, const env_set_t *set, char **command_argv)
{
    char cwd[4096];
    const char *workdir;
    char **argv;
    size_t cap;
    size_t pos;
    int i;
    int rc;

    if (options->image == NULL) {
        fprintf(stderr, "envdiag: docker engine needs --image IMAGE\n");
        return 2;
    }

    if (getcwd(cwd, sizeof(cwd)) == NULL)
        cwd[0] = '\0';

    workdir = options->chdir_path != NULL ? options->chdir_path : (cwd[0] != '\0' ? cwd : "/");
    cap = 16 + (set->len * 2) + (size_t)argv_len(command_argv);
    argv = xcalloc(cap, sizeof(argv[0]));
    pos = 0;

    argv[pos++] = xstrdup("docker");
    argv[pos++] = xstrdup("run");
    argv[pos++] = xstrdup("--rm");
    argv[pos++] = xstrdup("-i");

    if (options->no_network) {
        argv[pos++] = xstrdup("--network");
        argv[pos++] = xstrdup("none");
    }

    if (cwd[0] != '\0') {
        char *volume = NULL;

        xasprintf(&volume, "%s:%s", cwd, cwd);
        argv[pos++] = xstrdup("-v");
        argv[pos++] = volume;
    }

    argv[pos++] = xstrdup("-w");
    argv[pos++] = xstrdup(workdir);
    append_env_args(argv, &pos, set, "--env");
    argv[pos++] = xstrdup(options->image);

    for (i = 0; command_argv[i] != NULL; i++)
        argv[pos++] = xstrdup(command_argv[i]);

    argv[pos] = NULL;
    rc = exec_external(argv);
    free_exec_argv(argv);

    return rc;
}

static int run_lxc_sandbox(const sandbox_options_t *options, const env_set_t *set, char **command_argv)
{
    char **argv;
    size_t cap;
    size_t pos;
    int i;
    int rc;

    if (options->container == NULL) {
        fprintf(stderr, "envdiag: lxc engine needs --container NAME\n");
        return 2;
    }

    cap = 16 + set->len + (size_t)argv_len(command_argv);
    if (options->chdir_path != NULL)
        cap += 6;

    argv = xcalloc(cap, sizeof(argv[0]));
    pos = 0;

    argv[pos++] = xstrdup("lxc");
    argv[pos++] = xstrdup("exec");
    argv[pos++] = xstrdup(options->container);
    argv[pos++] = xstrdup("--");
    argv[pos++] = xstrdup("/usr/bin/env");
    argv[pos++] = xstrdup("-i");
    append_env_args(argv, &pos, set, NULL);

    if (options->chdir_path != NULL) {
        /*
         * lxc exec has no nice chdir flag here. Tiny sh hop so cd happens
         * inside the box, then the real command takes over.
         */
        argv[pos++] = xstrdup("/bin/sh");
        argv[pos++] = xstrdup("-c");
        argv[pos++] = xstrdup("cd \"$1\" || exit 126; shift; exec \"$@\"");
        argv[pos++] = xstrdup("envdiag-lxc");
        argv[pos++] = xstrdup(options->chdir_path);
    }

    for (i = 0; command_argv[i] != NULL; i++)
        argv[pos++] = xstrdup(command_argv[i]);

    argv[pos] = NULL;
    rc = exec_external(argv);
    free_exec_argv(argv);

    return rc;
}

static int parse_sandbox_options(int argc, char **argv, sandbox_options_t *options, int *command_index)
{
    int i;

    for (i = 0; i < argc; i++) {
        const char *value = NULL;
        int consumed;

        if (streq(argv[i], "--")) {
            *command_index = i + 1;
            return 0;
        }

        if (streq(argv[i], "-h") || streq(argv[i], "--help")) {
            command_usage("sandbox", stdout);
            return 1;
        }

        consumed = consume_value_arg(argc, argv, &i, "--engine", &value);
        if (consumed == 0) {
            if (parse_engine(value, &options->engine) != 0) {
                fprintf(stderr, "envdiag: unknown sandbox engine: %s\n", value);
                return -1;
            }
            continue;
        }
        if (consumed < 0)
            return -1;

        consumed = consume_value_arg(argc, argv, &i, "--image", &value);
        if (consumed == 0) {
            options->image = value;
            continue;
        }
        if (consumed < 0)
            return -1;

        consumed = consume_value_arg(argc, argv, &i, "--container", &value);
        if (consumed == 0) {
            options->container = value;
            continue;
        }
        if (consumed < 0)
            return -1;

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

        if (streq(argv[i], "--no-network")) {
            options->no_network = 1;
            continue;
        }

        if (streq(argv[i], "--network")) {
            options->no_network = 0;
            continue;
        }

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
            fprintf(stderr, "envdiag: unknown sandbox option: %s\n", argv[i]);
            return -1;
        }

        *command_index = i;
        return 0;
    }

    *command_index = argc;
    return 0;
}

static void print_sandbox_plan(const sandbox_options_t *options, sandbox_engine_t engine, const env_set_t *set, char **command_argv)
{
    print_command_title(stdout, "sandbox");
    fprintf(stdout, "engine: %s\n", sandbox_engine_name(engine));
    fprintf(stdout, "profile: %s\n", options->profile);
    if (options->image != NULL)
        fprintf(stdout, "image: %s\n", options->image);
    if (options->container != NULL)
        fprintf(stdout, "container: %s\n", options->container);
    if (options->chdir_path != NULL)
        fprintf(stdout, "chdir: %s\n", options->chdir_path);
    fprintf(stdout, "network: %s\n", options->no_network ? "off" : "on");
    fprintf(stdout, "command: ");
    print_command_for_humans(command_argv, stdout);
    fprintf(stdout, "\n\n");

    if (options->print_env || options->dry_run)
        print_env_text(set, options->redact, stdout);
}

int sandbox_main(int argc, char **argv)
{
    sandbox_options_t options;
    sandbox_engine_t engine;
    env_set_t set;
    char *error = NULL;
    int command_index;
    int parse_rc;
    int rc;

    sandbox_options_init(&options);
    env_set_init(&set);
    command_index = argc;

    parse_rc = parse_sandbox_options(argc, argv, &options, &command_index);
    if (parse_rc > 0) {
        sandbox_options_free(&options);
        env_set_free(&set);
        return 0;
    }
    if (parse_rc < 0) {
        sandbox_options_free(&options);
        env_set_free(&set);
        return 2;
    }

    if (command_index >= argc) {
        fprintf(stderr, "envdiag: sandbox requires a command\n");
        command_usage("sandbox", stderr);
        sandbox_options_free(&options);
        env_set_free(&set);
        return 2;
    }

    if (profile_build_env(options.profile, &set, &error) != 0) {
        fprintf(stderr, "envdiag: %s\n", error == NULL ? "failed to build profile" : error);
        free(error);
        sandbox_options_free(&options);
        env_set_free(&set);
        return 2;
    }

    if (apply_set_unset_options(&set, &options) != 0) {
        sandbox_options_free(&options);
        env_set_free(&set);
        return 2;
    }

    env_set_sort(&set);
    engine = pick_engine(&options);

    if (engine == SANDBOX_ENGINE_LXC && options.no_network) {
        fprintf(stderr, "envdiag: lxc exec cannot switch network off for an already running container\n");
        sandbox_options_free(&options);
        env_set_free(&set);
        return 2;
    }

    if (options.dry_run || options.print_env)
        print_sandbox_plan(&options, engine, &set, &argv[command_index]);

    if (options.dry_run) {
        sandbox_options_free(&options);
        env_set_free(&set);
        return 0;
    }

    switch (engine) {
    case SANDBOX_ENGINE_NATIVE:
        rc = run_native_sandbox(&options, &set, &argv[command_index]);
        break;
    case SANDBOX_ENGINE_DOCKER:
        rc = run_docker_sandbox(&options, &set, &argv[command_index]);
        break;
    case SANDBOX_ENGINE_LXC:
        rc = run_lxc_sandbox(&options, &set, &argv[command_index]);
        break;
    case SANDBOX_ENGINE_AUTO:
    default:
        rc = 2;
        break;
    }

    sandbox_options_free(&options);
    env_set_free(&set);

    return rc;
}
