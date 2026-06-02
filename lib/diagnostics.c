#include "envdiag.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

void diag_list_init(diag_list_t *list)
{
    list->items = NULL;
    list->len = 0;
    list->cap = 0;
}

void diag_list_add(diag_list_t *list, diag_severity_t severity, const char *id, const char *message, const char *detail)
{
    diag_item_t *item;

    if (list == NULL)
        return;

    if (list->len == list->cap) {
        size_t new_cap = list->cap == 0 ? 16 : list->cap * 2;

        list->items = xrealloc(list->items, new_cap * sizeof(list->items[0]));
        list->cap = new_cap;
    }

    item = &list->items[list->len++];
    item->severity = severity;
    item->id = xstrdup(id == NULL ? "unknown" : id);
    item->message = xstrdup(message == NULL ? "" : message);
    item->detail = xstrdup(detail == NULL ? "" : detail);
}

void diag_list_free(diag_list_t *list)
{
    size_t i;

    if (list == NULL)
        return;

    for (i = 0; i < list->len; i++) {
        free(list->items[i].id);
        free(list->items[i].message);
        free(list->items[i].detail);
    }

    free(list->items);
    list->items = NULL;
    list->len = 0;
    list->cap = 0;
}

size_t diag_list_count_severity(const diag_list_t *list, diag_severity_t severity)
{
    size_t i;
    size_t count;

    if (list == NULL)
        return 0;

    count = 0;
    for (i = 0; i < list->len; i++) {
        if (list->items[i].severity == severity)
            count++;
    }

    return count;
}

diag_score_t diagnostics_score(const diag_list_t *list)
{
    diag_score_t score;
    int total;

    score.errors = diag_list_count_severity(list, DIAG_ERROR);
    score.warnings = diag_list_count_severity(list, DIAG_WARNING);
    score.infos = diag_list_count_severity(list, DIAG_INFO);

    /*
     * Not science, just a quick cooked meter. Errors hit hard, info barely
     * pokes it.
     */
    total = 100;
    total -= (int)score.errors * 30;
    total -= (int)score.warnings * 10;
    total -= (int)score.infos * 2;

    if (total < 0)
        total = 0;
    if (total > 100)
        total = 100;

    score.total = total;

    if (score.errors > 0 || total < 50)
        score.label = "cooked";
    else if (score.warnings >= 3 || total < 75)
        score.label = "spicy";
    else if (score.warnings > 0 || score.infos > 0)
        score.label = "okay";
    else
        score.label = "clean";

    return score;
}

static void check_path_segment(const char *segment, size_t index, const string_list_t *seen, diag_list_t *list)
{
    struct stat st;
    char *detail = NULL;
    size_t i;

    /*
     * PATH empty slot means cwd. Yes really. This is why random shell vs init
     * bugs make people lose it.
     */
    if (segment == NULL || segment[0] == '\0') {
        xasprintf(&detail, "PATH segment %zu is empty, which means the current directory is searched.", index + 1);
        diag_list_add(list, DIAG_WARNING, "path_empty_segment", "PATH contains an empty segment", detail);
        free(detail);
        return;
    }

    if (segment[0] != '/') {
        xasprintf(&detail, "PATH segment %zu is relative: %s", index + 1, segment);
        diag_list_add(list, DIAG_WARNING, "path_relative_segment", "PATH contains a relative directory", detail);
        free(detail);
    }

    for (i = 0; i < seen->len; i++) {
        if (streq(seen->items[i], segment)) {
            xasprintf(&detail, "PATH segment %zu repeats an earlier directory: %s", index + 1, segment);
            diag_list_add(list, DIAG_INFO, "path_duplicate_segment", "PATH contains a duplicate directory", detail);
            free(detail);
            break;
        }
    }

    if (stat(segment, &st) != 0) {
        xasprintf(&detail, "PATH segment %zu does not exist or cannot be stat(2)'d: %s", index + 1, segment);
        diag_list_add(list, DIAG_WARNING, "path_missing_directory", "PATH references a missing directory", detail);
        free(detail);
        return;
    }

    if (!S_ISDIR(st.st_mode)) {
        xasprintf(&detail, "PATH segment %zu is not a directory: %s", index + 1, segment);
        diag_list_add(list, DIAG_ERROR, "path_not_directory", "PATH references something that is not a directory", detail);
        free(detail);
        return;
    }

    if (access(segment, X_OK) != 0) {
        xasprintf(&detail, "PATH segment %zu is not searchable by this process: %s", index + 1, segment);
        diag_list_add(list, DIAG_WARNING, "path_not_searchable", "PATH contains a directory without search permission", detail);
        free(detail);
    }

    if ((st.st_mode & S_IWOTH) != 0) {
        xasprintf(&detail, "PATH segment %zu is world writable: %s", index + 1, segment);
        diag_list_add(list, DIAG_WARNING, "path_world_writable", "PATH contains a world writable directory", detail);
        free(detail);
    }
}

static void check_path(const env_set_t *set, diag_list_t *list)
{
    const char *path;
    const char *start;
    const char *p;
    string_list_t seen;
    size_t index;

    path = env_set_get(set, "PATH");
    if (path == NULL) {
        diag_list_add(list, DIAG_ERROR, "path_unset", "PATH is not set", "Commands without a slash cannot be located with execvp style lookup.");
        return;
    }

    if (path[0] == '\0') {
        diag_list_add(list, DIAG_ERROR, "path_empty", "PATH is empty", "Commands without an absolute or relative slash path will not be found.");
        return;
    }

    string_list_init(&seen);
    start = path;
    index = 0;

    for (;;) {
        char *segment;
        size_t len;

        p = strchr(start, ':');
        len = p == NULL ? strlen(start) : (size_t)(p - start);
        segment = xstrndup(start, len);

        check_path_segment(segment, index, &seen, list);
        if (segment[0] != '\0')
            string_list_append(&seen, segment);

        free(segment);

        index++;
        if (p == NULL)
            break;
        start = p + 1;
    }

    string_list_free(&seen);
}

static int realpath_equal_or_unknown(const char *a, const char *b)
{
    char real_a[PATH_MAX];
    char real_b[PATH_MAX];

    if (a == NULL || b == NULL)
        return 0;

    if (realpath(a, real_a) == NULL || realpath(b, real_b) == NULL)
        return streq(a, b);

    return streq(real_a, real_b);
}

static void check_home(const env_set_t *set, diag_list_t *list)
{
    const char *home;
    struct stat st;
    char *detail = NULL;

    home = env_set_get(set, "HOME");
    if (home == NULL) {
        diag_list_add(list, DIAG_WARNING, "home_unset", "HOME is not set", "Many tools use HOME to locate config, caches, and credentials.");
        return;
    }

    if (home[0] == '\0') {
        diag_list_add(list, DIAG_WARNING, "home_empty", "HOME is empty", "An empty HOME often makes tools write into the current dir or just fail. Classic.");
        return;
    }

    if (stat(home, &st) != 0) {
        xasprintf(&detail, "HOME points to %s, which cannot be stat(2)'d.", home);
        diag_list_add(list, DIAG_WARNING, "home_missing", "HOME does not resolve to an existing directory", detail);
        free(detail);
        return;
    }

    if (!S_ISDIR(st.st_mode)) {
        xasprintf(&detail, "HOME points to %s, which is not a directory.", home);
        diag_list_add(list, DIAG_ERROR, "home_not_directory", "HOME is not a directory", detail);
        free(detail);
        return;
    }

    if (getuid() != 0 && st.st_uid != getuid()) {
        xasprintf(&detail, "HOME is owned by uid %ld, but the current uid is %ld.", (long)st.st_uid, (long)getuid());
        diag_list_add(list, DIAG_WARNING, "home_owner_mismatch", "HOME is not owned by the current user", detail);
        free(detail);
    }
}

static void check_pwd(const env_set_t *set, diag_list_t *list)
{
    const char *pwd;
    char cwd[PATH_MAX];
    char *detail = NULL;

    pwd = env_set_get(set, "PWD");
    if (pwd == NULL)
        return;

    if (getcwd(cwd, sizeof(cwd)) == NULL)
        return;

    if (!realpath_equal_or_unknown(pwd, cwd)) {
        xasprintf(&detail, "PWD is %s, but getcwd(3) reports %s.", pwd, cwd);
        diag_list_add(list, DIAG_INFO, "pwd_mismatch", "PWD differs from the process working directory", detail);
        free(detail);
    }
}

static void check_shell(const env_set_t *set, diag_list_t *list)
{
    const char *shell;
    struct stat st;
    char *detail = NULL;

    shell = env_set_get(set, "SHELL");
    if (shell == NULL || shell[0] == '\0') {
        diag_list_add(list, DIAG_INFO, "shell_unset", "SHELL is not set", "Launchers and services often skip SHELL. Not weird, just annoying.");
        return;
    }

    if (stat(shell, &st) != 0) {
        xasprintf(&detail, "SHELL points to %s, which cannot be stat(2)'d.", shell);
        diag_list_add(list, DIAG_WARNING, "shell_missing", "SHELL points to a missing path", detail);
        free(detail);
        return;
    }

    if (!S_ISREG(st.st_mode) && !S_ISLNK(st.st_mode)) {
        xasprintf(&detail, "SHELL points to %s, which is not a regular file or symlink.", shell);
        diag_list_add(list, DIAG_WARNING, "shell_not_file", "SHELL does not point to an executable file", detail);
        free(detail);
        return;
    }

    if (access(shell, X_OK) != 0) {
        xasprintf(&detail, "SHELL points to %s, but this process cannot execute it.", shell);
        diag_list_add(list, DIAG_WARNING, "shell_not_executable", "SHELL is not executable by this process", detail);
        free(detail);
    }
}

static void check_locale(const env_set_t *set, diag_list_t *list)
{
    const char *lang;
    const char *lc_all;
    const char *lc_ctype;

    lang = env_set_get(set, "LANG");
    lc_all = env_set_get(set, "LC_ALL");
    lc_ctype = env_set_get(set, "LC_CTYPE");

    if ((lang == NULL || lang[0] == '\0') &&
        (lc_all == NULL || lc_all[0] == '\0') &&
        (lc_ctype == NULL || lc_ctype[0] == '\0')) {
        diag_list_add(list, DIAG_INFO, "locale_unset", "No primary locale variable is set", "Programs may fall back to the C locale. Sorting, parsing, and Unicode can get cursed.");
    }
}

static void check_tmpdir(const env_set_t *set, diag_list_t *list)
{
    const char *tmpdir;
    struct stat st;
    char *detail = NULL;

    tmpdir = env_set_get(set, "TMPDIR");
    if (tmpdir == NULL || tmpdir[0] == '\0')
        return;

    if (stat(tmpdir, &st) != 0) {
        xasprintf(&detail, "TMPDIR points to %s, which cannot be stat(2)'d.", tmpdir);
        diag_list_add(list, DIAG_WARNING, "tmpdir_missing", "TMPDIR points to a missing path", detail);
        free(detail);
        return;
    }

    if (!S_ISDIR(st.st_mode)) {
        xasprintf(&detail, "TMPDIR points to %s, which is not a directory.", tmpdir);
        diag_list_add(list, DIAG_ERROR, "tmpdir_not_directory", "TMPDIR is not a directory", detail);
        free(detail);
        return;
    }

    if (access(tmpdir, W_OK | X_OK) != 0) {
        xasprintf(&detail, "TMPDIR points to %s, but this process cannot create temporary entries there.", tmpdir);
        diag_list_add(list, DIAG_WARNING, "tmpdir_not_usable", "TMPDIR is not writable or searchable", detail);
        free(detail);
    }
}

static void check_xdg_runtime_dir(const env_set_t *set, diag_list_t *list)
{
    const char *runtime_dir;
    struct stat st;
    char *detail = NULL;

    runtime_dir = env_set_get(set, "XDG_RUNTIME_DIR");
    if (runtime_dir == NULL || runtime_dir[0] == '\0')
        return;

    if (stat(runtime_dir, &st) != 0) {
        xasprintf(&detail, "XDG_RUNTIME_DIR points to %s, which cannot be stat(2)'d.", runtime_dir);
        diag_list_add(list, DIAG_WARNING, "xdg_runtime_missing", "XDG_RUNTIME_DIR points to a missing path", detail);
        free(detail);
        return;
    }

    if (!S_ISDIR(st.st_mode)) {
        xasprintf(&detail, "XDG_RUNTIME_DIR points to %s, which is not a directory.", runtime_dir);
        diag_list_add(list, DIAG_ERROR, "xdg_runtime_not_directory", "XDG_RUNTIME_DIR is not a directory", detail);
        free(detail);
        return;
    }

    if (st.st_uid != getuid()) {
        xasprintf(&detail, "XDG_RUNTIME_DIR is owned by uid %ld, but the current uid is %ld.", (long)st.st_uid, (long)getuid());
        diag_list_add(list, DIAG_WARNING, "xdg_runtime_owner_mismatch", "XDG_RUNTIME_DIR is not owned by the current user", detail);
        free(detail);
    }

    if ((st.st_mode & 0777) != 0700) {
        xasprintf(&detail, "XDG_RUNTIME_DIR permissions are %03o; 0700 is expected.", (unsigned int)(st.st_mode & 0777));
        diag_list_add(list, DIAG_WARNING, "xdg_runtime_permissions", "XDG_RUNTIME_DIR permissions are unusual", detail);
        free(detail);
    }
}

static void check_high_impact_variables(const env_set_t *set, diag_list_t *list)
{
    static const char *library_vars[] = {
        "LD_PRELOAD",
        "LD_LIBRARY_PATH",
        "DYLD_LIBRARY_PATH",
        "PYTHONPATH",
        "PERL5LIB",
        "RUBYLIB",
        "GEM_HOME",
        "GEM_PATH",
        "NODE_PATH",
        NULL
    };
    static const char *proxy_vars[] = {
        "http_proxy",
        "https_proxy",
        "HTTP_PROXY",
        "HTTPS_PROXY",
        "ALL_PROXY",
        "NO_PROXY",
        NULL
    };
    size_t i;

    for (i = 0; library_vars[i] != NULL; i++) {
        const char *value = env_set_get(set, library_vars[i]);
        char *detail = NULL;

        if (value == NULL || value[0] == '\0')
            continue;

        if (streq(library_vars[i], "LD_PRELOAD")) {
            xasprintf(&detail, "%s is set. It can change every dynamically linked program started from this environment.", library_vars[i]);
            diag_list_add(list, DIAG_WARNING, "dynamic_loader_preload", "LD_PRELOAD is set", detail);
        } else {
            xasprintf(&detail, "%s is set. It can change module or shared library lookup for some programs.", library_vars[i]);
            diag_list_add(list, DIAG_INFO, "language_or_loader_path", "A language or loader search path is set", detail);
        }

        free(detail);
    }

    for (i = 0; proxy_vars[i] != NULL; i++) {
        const char *value = env_set_get(set, proxy_vars[i]);
        char *detail = NULL;

        if (value == NULL || value[0] == '\0')
            continue;

        xasprintf(&detail, "%s is set. Network tools may route traffic through a proxy.", proxy_vars[i]);
        diag_list_add(list, DIAG_INFO, "proxy_variable_set", "A proxy environment variable is set", detail);
        free(detail);
    }
}

static void check_launcher_hints(const env_set_t *set, diag_list_t *list)
{
    /*
     * Not proof, just crumbs. Env can be spoofed, but these still answer
     * "did sudo or systemd touch this" fast enough.
     */
    if (env_set_get(set, "SUDO_USER") != NULL || env_set_get(set, "SUDO_UID") != NULL) {
        diag_list_add(list, DIAG_INFO, "sudo_environment", "sudo related variables are present", "Looks like sudo touched this env, or someone preserved sudo bits.");
    }

    if (env_set_get(set, "INVOCATION_ID") != NULL || env_set_get(set, "JOURNAL_STREAM") != NULL || env_set_get(set, "SYSTEMD_EXEC_PID") != NULL) {
        diag_list_add(list, DIAG_INFO, "systemd_environment", "systemd related variables are present", "Looks like a systemd unit or inherited unit env is involved.");
    }

    if (env_set_get(set, "SSH_CONNECTION") != NULL || env_set_get(set, "SSH_CLIENT") != NULL) {
        diag_list_add(list, DIAG_INFO, "ssh_environment", "SSH related variables are present", "Looks like this is inside an SSH session.");
    }

    if (env_set_get(set, "DISPLAY") != NULL || env_set_get(set, "WAYLAND_DISPLAY") != NULL) {
        diag_list_add(list, DIAG_INFO, "graphical_session", "GUI session variables are present", "GUI apps may need DISPLAY, WAYLAND_DISPLAY, XAUTHORITY, and DBUS_SESSION_BUS_ADDRESS.");
    }
}

static void check_sensitive_variables(const env_set_t *set, diag_list_t *list)
{
    size_t i;
    size_t count;

    count = 0;
    for (i = 0; i < set->len; i++) {
        if (set->entries[i].sensitive && set->entries[i].value != NULL && set->entries[i].value[0] != '\0')
            count++;
    }

    if (count > 0) {
        char *detail = NULL;

        xasprintf(&detail, "%zu variable%s matched envdiag's conservative sensitive name patterns.", count, count == 1 ? "" : "s");
        diag_list_add(list, DIAG_INFO, "sensitive_variables_present", "Potentially sensitive variables are present", detail);
        free(detail);
    }
}

static void check_exec_size(const env_set_t *set, diag_list_t *list)
{
    size_t i;
    size_t total;
    long arg_max;

    total = 0;
    for (i = 0; i < set->len; i++) {
        total += strlen(set->entries[i].name) + 1 + strlen(set->entries[i].value) + 1;
    }

    arg_max = sysconf(_SC_ARG_MAX);
    if (arg_max > 0 && total > (size_t)arg_max / 2) {
        char *detail = NULL;

        xasprintf(&detail, "Environment is approximately %zu bytes; ARG_MAX is %ld bytes.", total, arg_max);
        diag_list_add(list, DIAG_WARNING, "environment_large", "Environment is large enough to affect execve", detail);
        free(detail);
    }
}

void diagnostics_build(const env_set_t *set, diag_list_t *list)
{
    if (set == NULL || list == NULL)
        return;

    check_path(set, list);
    check_home(set, list);
    check_pwd(set, list);
    check_shell(set, list);
    check_locale(set, list);
    check_tmpdir(set, list);
    check_xdg_runtime_dir(set, list);
    check_high_impact_variables(set, list);
    check_launcher_hints(set, list);
    check_sensitive_variables(set, list);
    check_exec_size(set, list);
}
