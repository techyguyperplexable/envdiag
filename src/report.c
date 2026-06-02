#include "envdiag.h"

#include <limits.h>
#include <pwd.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

static int entry_ptr_compare(const void *a, const void *b)
{
    const env_entry_t *const *ea = a;
    const env_entry_t *const *eb = b;

    return strcmp((*ea)->name, (*eb)->name);
}

static env_entry_t **sorted_entry_ptrs(const env_set_t *set)
{
    env_entry_t **items;
    size_t i;

    items = xcalloc(set->len == 0 ? 1 : set->len, sizeof(items[0]));
    for (i = 0; i < set->len; i++)
        items[i] = (env_entry_t *)&set->entries[i];

    qsort(items, set->len, sizeof(items[0]), entry_ptr_compare);
    return items;
}

static void print_process_text(FILE *out)
{
    struct utsname uts;
    char cwd[PATH_MAX];
    mode_t mask;
    struct passwd *pw;
    time_t now;

    now = time(NULL);

    fprintf(out, "Process\n");
    fprintf(out, "  envdiag: %s\n", ENVDIAG_VERSION);
    fprintf(out, "  generated: %ld\n", (long)now);
    fprintf(out, "  pid: %ld\n", (long)getpid());
    fprintf(out, "  uid: %ld\n", (long)getuid());
    fprintf(out, "  euid: %ld\n", (long)geteuid());
    fprintf(out, "  gid: %ld\n", (long)getgid());
    fprintf(out, "  egid: %ld\n", (long)getegid());

    pw = getpwuid(getuid());
    if (pw != NULL)
        fprintf(out, "  user: %s\n", pw->pw_name);

    if (getcwd(cwd, sizeof(cwd)) != NULL)
        fprintf(out, "  cwd: %s\n", cwd);
    else
        fprintf(out, "  cwd: <unavailable>\n");

    mask = umask(0);
    umask(mask);
    fprintf(out, "  umask: %03o\n", (unsigned int)mask);

    if (uname(&uts) == 0) {
        fprintf(out, "  kernel: %s %s %s\n", uts.sysname, uts.release, uts.machine);
        fprintf(out, "  nodename: %s\n", uts.nodename);
    }

    fprintf(out, "\n");
}

static void print_rlimit_line(FILE *out, const char *name, int resource)
{
    struct rlimit rl;

    if (getrlimit(resource, &rl) != 0)
        return;

    fprintf(out, "  %s: ", name);
    if (rl.rlim_cur == RLIM_INFINITY)
        fprintf(out, "soft=unlimited ");
    else
        fprintf(out, "soft=%llu ", (unsigned long long)rl.rlim_cur);

    if (rl.rlim_max == RLIM_INFINITY)
        fprintf(out, "hard=unlimited\n");
    else
        fprintf(out, "hard=%llu\n", (unsigned long long)rl.rlim_max);
}

static void print_limits_text(FILE *out)
{
    fprintf(out, "Limits\n");
    print_rlimit_line(out, "nofile", RLIMIT_NOFILE);
    print_rlimit_line(out, "nproc", RLIMIT_NPROC);
    print_rlimit_line(out, "core", RLIMIT_CORE);
    print_rlimit_line(out, "stack", RLIMIT_STACK);
    fprintf(out, "\n");
}

void print_env_text(const env_set_t *set, int redact, FILE *out)
{
    env_entry_t **items;
    size_t i;

    items = sorted_entry_ptrs(set);

    fprintf(out, "Environment (%zu entries)\n", set->len);
    for (i = 0; i < set->len; i++) {
        const env_entry_t *entry = items[i];
        const char *value = display_env_value(entry, redact);

        if (entry->sensitive && redact)
            fprintf(out, "  %s=%s  [sensitive]\n", entry->name, value);
        else
            fprintf(out, "  %s=%s\n", entry->name, value);
    }
    fprintf(out, "\n");

    free(items);
}

void print_env_shell(const env_set_t *set, int redact, FILE *out)
{
    env_entry_t **items;
    size_t i;

    items = sorted_entry_ptrs(set);

    for (i = 0; i < set->len; i++) {
        const env_entry_t *entry = items[i];
        const char *value = display_env_value(entry, redact);
        char *quoted;

        if (!valid_env_name(entry->name)) {
            fprintf(out, "# skipped invalid shell identifier: %s\n", entry->name);
            continue;
        }

        quoted = shell_quote(value);
        fprintf(out, "export %s=%s\n", entry->name, quoted);
        free(quoted);
    }

    free(items);
}

static void print_dump_flags(const env_entry_t *entry, int redact, FILE *out)
{
    int wrote = 0;

    if (entry->sensitive) {
        fputs("sensitive", out);
        wrote = 1;
    }

    if (redact && entry->sensitive) {
        if (wrote)
            fputc(',', out);
        fputs("redacted", out);
        wrote = 1;
    } else if (entry->redacted) {
        if (wrote)
            fputc(',', out);
        fputs("redacted", out);
        wrote = 1;
    }

    if (!wrote)
        fputc('-', out);
}

static void print_dump(const env_set_t *set, int redact, FILE *out)
{
    env_entry_t **items;
    size_t i;
    char *escaped;
    time_t now;

    /*
     * Boring dump on purpose. Diff parser should not have to think.
     */
    now = time(NULL);
    fprintf(out, "envdiag_capture_v1\n");
    fprintf(out, "meta\tversion\t%s\n", ENVDIAG_VERSION);
    fprintf(out, "meta\tgenerated_unix\t%ld\n", (long)now);
    fprintf(out, "meta\tuid\t%ld\n", (long)getuid());
    fprintf(out, "meta\teuid\t%ld\n", (long)geteuid());
    fprintf(out, "meta\tgid\t%ld\n", (long)getgid());
    fprintf(out, "meta\tegid\t%ld\n", (long)getegid());

    items = sorted_entry_ptrs(set);
    for (i = 0; i < set->len; i++) {
        const env_entry_t *entry = items[i];
        const char *value = display_env_value(entry, redact);
        char *name_escaped;

        name_escaped = dump_escape(entry->name);
        escaped = dump_escape(value);
        fprintf(out, "env\t%s\t", name_escaped);
        print_dump_flags(entry, redact, out);
        fprintf(out, "\t%s\n", escaped);
        free(name_escaped);
        free(escaped);
    }

    fprintf(out, "end\n");
    free(items);
}

static void print_json_metadata(FILE *out)
{
    struct utsname uts;
    char cwd[PATH_MAX];
    mode_t mask;
    time_t now;

    now = time(NULL);
    mask = umask(0);
    umask(mask);

    fprintf(out, "  \"metadata\": {\n");
    fprintf(out, "    \"version\": \"%s\",\n", ENVDIAG_VERSION);
    fprintf(out, "    \"generated_unix\": %ld,\n", (long)now);
    fprintf(out, "    \"pid\": %ld,\n", (long)getpid());
    fprintf(out, "    \"uid\": %ld,\n", (long)getuid());
    fprintf(out, "    \"euid\": %ld,\n", (long)geteuid());
    fprintf(out, "    \"gid\": %ld,\n", (long)getgid());
    fprintf(out, "    \"egid\": %ld,\n", (long)getegid());
    fprintf(out, "    \"umask\": \"%03o\"", (unsigned int)mask);

    if (getcwd(cwd, sizeof(cwd)) != NULL) {
        char *escaped = json_escape(cwd);

        fprintf(out, ",\n    \"cwd\": %s", escaped);
        free(escaped);
    }

    if (uname(&uts) == 0) {
        char *sysname = json_escape(uts.sysname);
        char *release = json_escape(uts.release);
        char *machine = json_escape(uts.machine);
        char *nodename = json_escape(uts.nodename);

        fprintf(out, ",\n    \"kernel\": {\"sysname\": %s, \"release\": %s, \"machine\": %s, \"nodename\": %s}", sysname, release, machine, nodename);
        free(sysname);
        free(release);
        free(machine);
        free(nodename);
    }

    fprintf(out, "\n  }");
}

static void print_json_environment(const env_set_t *set, int redact, FILE *out)
{
    env_entry_t **items;
    size_t i;

    items = sorted_entry_ptrs(set);

    fprintf(out, "  \"environment\": [\n");
    for (i = 0; i < set->len; i++) {
        const env_entry_t *entry = items[i];
        const char *value = display_env_value(entry, redact);
        char *name_json = json_escape(entry->name);
        char *value_json = json_escape(value);

        fprintf(out, "    {\"name\": %s, \"value\": %s, \"sensitive\": %s, \"redacted\": %s}%s\n",
                name_json,
                value_json,
                entry->sensitive ? "true" : "false",
                (redact && entry->sensitive) || entry->redacted ? "true" : "false",
                i + 1 == set->len ? "" : ",");

        free(name_json);
        free(value_json);
    }
    fprintf(out, "  ]");

    free(items);
}

static void print_json_diagnostics(const diag_list_t *diagnostics, FILE *out)
{
    size_t i;

    fprintf(out, "  \"diagnostics\": [\n");

    if (diagnostics != NULL) {
        for (i = 0; i < diagnostics->len; i++) {
            const diag_item_t *item = &diagnostics->items[i];
            char *id_json = json_escape(item->id);
            char *severity_json = json_escape(severity_name(item->severity));
            char *message_json = json_escape(item->message);
            char *detail_json = json_escape(item->detail);

            fprintf(out, "    {\"severity\": %s, \"id\": %s, \"message\": %s, \"detail\": %s}%s\n",
                    severity_json,
                    id_json,
                    message_json,
                    detail_json,
                    i + 1 == diagnostics->len ? "" : ",");

            free(id_json);
            free(severity_json);
            free(message_json);
            free(detail_json);
        }
    }

    fprintf(out, "  ]");
}

static void print_json_score(const diag_list_t *diagnostics, FILE *out)
{
    diag_score_t score;
    char *label_json;

    score = diagnostics_score(diagnostics);
    label_json = json_escape(score.label);

    fprintf(out, "  \"score\": {\"total\": %d, \"label\": %s, \"errors\": %zu, \"warnings\": %zu, \"infos\": %zu}",
            score.total,
            label_json,
            score.errors,
            score.warnings,
            score.infos);

    free(label_json);
}

void print_env_json_object(const env_set_t *set, const diag_list_t *diagnostics, int redact, FILE *out)
{
    fprintf(out, "{\n");
    print_json_metadata(out);
    fprintf(out, ",\n");
    print_json_environment(set, redact, out);
    fprintf(out, ",\n");
    print_json_diagnostics(diagnostics, out);
    if (diagnostics != NULL) {
        fprintf(out, ",\n");
        print_json_score(diagnostics, out);
    }
    fprintf(out, "\n}\n");
}

void print_diagnostics_text(const diag_list_t *diagnostics, FILE *out)
{
    size_t i;
    diag_score_t score;

    score = diagnostics_score(diagnostics);

    if (diagnostics == NULL || diagnostics->len == 0) {
        fprintf(out, "Diagnostics\n");
        fprintf(out, "  score: %d/100 (%s)\n", score.total, score.label);
        fprintf(out, "  no issues found\n\n");
        return;
    }

    fprintf(out, "Diagnostics (%zu items: %zu error, %zu warning, %zu info)\n",
            diagnostics->len,
            diag_list_count_severity(diagnostics, DIAG_ERROR),
            diag_list_count_severity(diagnostics, DIAG_WARNING),
            diag_list_count_severity(diagnostics, DIAG_INFO));
    fprintf(out, "  score: %d/100 (%s)\n", score.total, score.label);

    for (i = 0; i < diagnostics->len; i++) {
        const diag_item_t *item = &diagnostics->items[i];

        fprintf(out, "  [%s] %s: %s\n", severity_name(item->severity), item->id, item->message);
        if (item->detail != NULL && item->detail[0] != '\0')
            fprintf(out, "        %s\n", item->detail);
    }

    fprintf(out, "\n");
}

int report_capture(const env_set_t *set, const capture_options_t *options)
{
    diag_list_t diagnostics;
    FILE *out;

    if (set == NULL || options == NULL)
        return -1;

    out = options->out == NULL ? stdout : options->out;
    diag_list_init(&diagnostics);

    if (options->include_diagnostics)
        diagnostics_build(set, &diagnostics);

    switch (options->format) {
    case OUTPUT_TEXT:
        print_command_title(out, "capture");
        print_process_text(out);
        print_limits_text(out);
        print_env_text(set, options->redact, out);
        if (options->include_diagnostics)
            print_diagnostics_text(&diagnostics, out);
        break;
    case OUTPUT_DUMP:
        print_dump(set, options->redact, out);
        break;
    case OUTPUT_SHELL:
        print_env_shell(set, options->redact, out);
        break;
    case OUTPUT_JSON:
        print_env_json_object(set, options->include_diagnostics ? &diagnostics : NULL, options->redact, out);
        break;
    }

    diag_list_free(&diagnostics);
    return ferror(out) ? -1 : 0;
}

static void print_command_section(const env_set_t *set, int argc, char **argv, FILE *out)
{
    int i;

    if (argc <= 0)
        return;

    fprintf(out, "Command lookup\n");
    for (i = 0; i < argc; i++)
        command_resolve_report(set, argv[i], out);
    fprintf(out, "\n");
}

static void print_doctor_json(const env_set_t *set, const diag_list_t *diagnostics, int redact, int argc, char **argv, FILE *out)
{
    int first;
    int i;

    fprintf(out, "{\n");
    print_json_metadata(out);
    fprintf(out, ",\n");
    print_json_environment(set, redact, out);
    fprintf(out, ",\n");
    print_json_diagnostics(diagnostics, out);
    fprintf(out, ",\n");
    print_json_score(diagnostics, out);
    fprintf(out, ",\n");
    fprintf(out, "  \"commands\": [\n");

    first = 1;
    for (i = 0; i < argc; i++)
        command_resolve_json(set, argv[i], out, &first);

    fprintf(out, "\n  ]\n");
    fprintf(out, "}\n");
}

int report_doctor(const env_set_t *set, const diag_list_t *diagnostics, const doctor_options_t *options, int argc, char **argv)
{
    FILE *out;

    if (set == NULL || diagnostics == NULL || options == NULL)
        return -1;

    out = options->out == NULL ? stdout : options->out;

    if (options->format == OUTPUT_JSON) {
        print_doctor_json(set, diagnostics, options->redact, argc, argv, out);
        return ferror(out) ? -1 : 0;
    }

    print_command_title(out, "doctor");
    print_process_text(out);
    print_limits_text(out);
    print_diagnostics_text(diagnostics, out);
    print_command_section(set, argc, argv, out);

    return ferror(out) ? -1 : 0;
}

static char *strip_newline(char *line)
{
    size_t len;

    if (line == NULL)
        return line;

    len = strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
        line[len - 1] = '\0';
        len--;
    }

    return line;
}

static int parse_dump_flags(const char *flags, int *sensitive, int *redacted)
{
    char *copy;
    char *saveptr = NULL;
    char *token;

    *sensitive = 0;
    *redacted = 0;

    if (flags == NULL || flags[0] == '\0' || streq(flags, "-"))
        return 0;

    copy = xstrdup(flags);
    token = strtok_r(copy, ",", &saveptr);
    while (token != NULL) {
        if (streq(token, "sensitive"))
            *sensitive = 1;
        else if (streq(token, "redacted"))
            *redacted = 1;
        else {
            free(copy);
            return -1;
        }
        token = strtok_r(NULL, ",", &saveptr);
    }

    free(copy);
    return 0;
}

int load_dump_file(const char *path, env_set_t *set)
{
    FILE *fp;
    char *line = NULL;
    size_t line_cap = 0;
    ssize_t line_len;
    unsigned long line_no;
    int header_seen;
    int rc;

    /*
     * Bad dump means bail. Guessing here makes fake diffs and nobody needs
     * that at 2am.
     */
    fp = fopen(path, "r");
    if (fp == NULL)
        return -1;

    header_seen = 0;
    line_no = 0;
    rc = 0;

    while ((line_len = getline(&line, &line_cap, fp)) >= 0) {
        char *first;
        char *second;
        char *third;
        char *fourth;

        (void)line_len;
        line_no++;
        strip_newline(line);

        if (line[0] == '\0')
            continue;

        if (!header_seen) {
            if (!streq(line, "envdiag_capture_v1") && !streq(line, "envdiag-capture-v1")) {
                fprintf(stderr, "envdiag: %s:%lu: not an envdiag dump file\n", path, line_no);
                rc = -1;
                break;
            }
            header_seen = 1;
            continue;
        }

        if (streq(line, "end"))
            break;

        first = line;
        second = strchr(first, '\t');
        if (second == NULL) {
            fprintf(stderr, "envdiag: %s:%lu: malformed dump line\n", path, line_no);
            rc = -1;
            break;
        }
        *second++ = '\0';

        if (streq(first, "meta"))
            continue;

        if (!streq(first, "env")) {
            fprintf(stderr, "envdiag: %s:%lu: unknown dump record type: %s\n", path, line_no, first);
            rc = -1;
            break;
        }

        third = strchr(second, '\t');
        if (third == NULL) {
            fprintf(stderr, "envdiag: %s:%lu: malformed env record\n", path, line_no);
            rc = -1;
            break;
        }
        *third++ = '\0';

        fourth = strchr(third, '\t');
        if (fourth == NULL) {
            fprintf(stderr, "envdiag: %s:%lu: malformed env record\n", path, line_no);
            rc = -1;
            break;
        }
        *fourth++ = '\0';

        {
            char *name = NULL;
            char *value = NULL;
            int sensitive = 0;
            int redacted = 0;

            if (dump_unescape(second, &name) != 0 || dump_unescape(fourth, &value) != 0 || parse_dump_flags(third, &sensitive, &redacted) != 0) {
                fprintf(stderr, "envdiag: %s:%lu: malformed env record encoding\n", path, line_no);
                free(name);
                free(value);
                rc = -1;
                break;
            }

            if (env_set_add(set, name, value, sensitive, redacted) != 0) {
                fprintf(stderr, "envdiag: %s:%lu: invalid environment name: %s\n", path, line_no, name);
                free(name);
                free(value);
                rc = -1;
                break;
            }

            free(name);
            free(value);
        }
    }

    if (!header_seen && rc == 0) {
        fprintf(stderr, "envdiag: %s: empty dump file\n", path);
        rc = -1;
    }

    free(line);
    if (fclose(fp) != 0 && rc == 0)
        rc = -1;

    return rc;
}

static int diff_entry_compare_name(const env_entry_t *left, const env_entry_t *right)
{
    if (left == NULL && right == NULL)
        return 0;
    if (left == NULL)
        return 1;
    if (right == NULL)
        return -1;
    return strcmp(left->name, right->name);
}

static void print_diff_value(FILE *out, const env_entry_t *entry, int redact)
{
    if (entry == NULL) {
        fputs("<missing>", out);
        return;
    }

    if (redact && entry->sensitive)
        fputs("<redacted>", out);
    else
        fputs(entry->value, out);
}

int report_diff_files(const char *left_path, const char *right_path, int redact, FILE *out)
{
    env_set_t left;
    env_set_t right;
    size_t i;
    size_t j;
    size_t added;
    size_t removed;
    size_t changed;
    int rc;

    env_set_init(&left);
    env_set_init(&right);

    if (load_dump_file(left_path, &left) != 0) {
        env_set_free(&left);
        env_set_free(&right);
        return 2;
    }

    if (load_dump_file(right_path, &right) != 0) {
        env_set_free(&left);
        env_set_free(&right);
        return 2;
    }

    env_set_sort(&left);
    env_set_sort(&right);

    print_command_title(out, "diff");
    fprintf(out, "left:  %s (%zu entries)\n", left_path, left.len);
    fprintf(out, "right: %s (%zu entries)\n\n", right_path, right.len);

    i = 0;
    j = 0;
    added = 0;
    removed = 0;
    changed = 0;

    while (i < left.len || j < right.len) {
        env_entry_t *le = i < left.len ? &left.entries[i] : NULL;
        env_entry_t *re = j < right.len ? &right.entries[j] : NULL;
        int cmp = diff_entry_compare_name(le, re);

        if (cmp < 0) {
            fprintf(out, "- %s=", le->name);
            print_diff_value(out, le, redact);
            fprintf(out, "\n");
            removed++;
            i++;
            continue;
        }

        if (cmp > 0) {
            fprintf(out, "+ %s=", re->name);
            print_diff_value(out, re, redact);
            fprintf(out, "\n");
            added++;
            j++;
            continue;
        }

        if (!streq(le->value, re->value) || le->redacted != re->redacted) {
            fprintf(out, "~ %s: ", le->name);
            print_diff_value(out, le, redact);
            fprintf(out, " -> ");
            print_diff_value(out, re, redact);
            fprintf(out, "\n");
            changed++;
        }

        i++;
        j++;
    }

    fprintf(out, "\nsummary: %zu added, %zu removed, %zu changed\n", added, removed, changed);
    rc = (added + removed + changed) == 0 ? 0 : 1;

    env_set_free(&left);
    env_set_free(&right);

    return rc;
}

static int path_candidate_is_executable(const char *path, struct stat *st_out)
{
    struct stat st;

    if (stat(path, &st) != 0)
        return 0;

    if (!S_ISREG(st.st_mode) && !S_ISLNK(st.st_mode))
        return 0;

    if (access(path, X_OK) != 0)
        return 0;

    if (st_out != NULL)
        *st_out = st;

    return 1;
}

static int command_report_direct(const char *command, FILE *out)
{
    struct stat st;

    fprintf(out, "  %s\n", command);
    if (stat(command, &st) != 0) {
        fprintf(out, "    not found: %s\n", strerror(errno));
        return 1;
    }

    if (!S_ISREG(st.st_mode) && !S_ISLNK(st.st_mode)) {
        fprintf(out, "    exists but is not a regular executable file\n");
        return 1;
    }

    if (access(command, X_OK) != 0) {
        fprintf(out, "    exists but is not executable by this process: %s\n", strerror(errno));
        return 1;
    }

    fprintf(out, "    executable: yes\n");
    return 0;
}

int command_resolve_report(const env_set_t *set, const char *command, FILE *out)
{
    const char *path;
    const char *start;
    const char *p;
    size_t matches;
    size_t index;

    /*
     * Show all PATH hits. Shadowed binaries waste hours.
     */
    if (command == NULL || command[0] == '\0') {
        fprintf(out, "  <empty command>\n");
        fprintf(out, "    invalid command name\n");
        return 2;
    }

    if (contains_char(command, '/')) {
        return command_report_direct(command, out);
    }

    fprintf(out, "  %s\n", command);
    path = env_set_get(set, "PATH");
    if (path == NULL || path[0] == '\0') {
        fprintf(out, "    PATH is not set or is empty\n");
        return 1;
    }

    matches = 0;
    index = 0;
    start = path;

    for (;;) {
        char *segment;
        char *candidate;
        size_t len;

        p = strchr(start, ':');
        len = p == NULL ? strlen(start) : (size_t)(p - start);
        segment = xstrndup(start, len);

        if (segment[0] == '\0')
            xasprintf(&candidate, "./%s", command);
        else
            xasprintf(&candidate, "%s/%s", segment, command);

        if (path_candidate_is_executable(candidate, NULL)) {
            fprintf(out, "    [%zu] %s\n", index + 1, candidate);
            matches++;
        }

        free(segment);
        free(candidate);

        index++;
        if (p == NULL)
            break;
        start = p + 1;
    }

    if (matches == 0) {
        fprintf(out, "    not found in PATH\n");
        return 1;
    }

    if (matches > 1)
        fprintf(out, "    note: %zu executable matches; the first one wins\n", matches);

    return 0;
}

int command_resolve_json(const env_set_t *set, const char *command, FILE *out, int *first)
{
    const char *path;
    const char *start;
    const char *p;
    char *command_json;
    size_t matches;
    size_t index;
    int direct;

    if (first != NULL && !*first)
        fprintf(out, ",\n");
    if (first != NULL)
        *first = 0;

    command_json = json_escape(command == NULL ? "" : command);
    fprintf(out, "    {\"command\": %s, ", command_json);
    free(command_json);

    if (command == NULL || command[0] == '\0') {
        fprintf(out, "\"valid\": false, \"matches\": []}");
        return 2;
    }

    direct = contains_char(command, '/');
    fprintf(out, "\"valid\": true, \"direct\": %s, \"matches\": [", direct ? "true" : "false");

    if (direct) {
        int found = 0;

        if (path_candidate_is_executable(command, NULL)) {
            char *path_json = json_escape(command);

            fprintf(out, "%s", path_json);
            free(path_json);
            found = 1;
        }
        fprintf(out, "]}");
        return found ? 0 : 1;
    }

    path = env_set_get(set, "PATH");
    if (path == NULL || path[0] == '\0') {
        fprintf(out, "]}");
        return 1;
    }

    matches = 0;
    index = 0;
    start = path;

    for (;;) {
        char *segment;
        char *candidate;
        size_t len;

        p = strchr(start, ':');
        len = p == NULL ? strlen(start) : (size_t)(p - start);
        segment = xstrndup(start, len);

        if (segment[0] == '\0')
            xasprintf(&candidate, "./%s", command);
        else
            xasprintf(&candidate, "%s/%s", segment, command);

        if (path_candidate_is_executable(candidate, NULL)) {
            char *candidate_json = json_escape(candidate);

            if (matches > 0)
                fprintf(out, ", ");
            fprintf(out, "%s", candidate_json);
            free(candidate_json);
            matches++;
        }

        free(segment);
        free(candidate);

        index++;
        if (p == NULL)
            break;
        start = p + 1;
    }

    (void)index;
    fprintf(out, "]}");
    return matches == 0 ? 1 : 0;
}
