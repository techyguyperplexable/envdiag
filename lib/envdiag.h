#ifndef ENVDIAG_H
#define ENVDIAG_H

/*
 * Internal header. Do not install this as API just because it has a .h suffix.
 */

#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <sys/types.h>

#define ENVDIAG_VERSION "0.0.2"
#define ENVDIAG_MADE_BY "Made by josh :)"

typedef enum output_format {
    OUTPUT_TEXT,
    OUTPUT_DUMP,
    OUTPUT_SHELL,
    OUTPUT_JSON
} output_format_t;

typedef enum diag_severity {
    DIAG_INFO,
    DIAG_WARNING,
    DIAG_ERROR
} diag_severity_t;

typedef struct env_entry {
    char *name;
    char *value;
    int sensitive;
    int redacted;
} env_entry_t;

typedef struct env_set {
    env_entry_t *entries;
    size_t len;
    size_t cap;
} env_set_t;

typedef struct diag_item {
    diag_severity_t severity;
    char *id;
    char *message;
    char *detail;
} diag_item_t;

typedef struct diag_list {
    diag_item_t *items;
    size_t len;
    size_t cap;
} diag_list_t;

typedef struct diag_score {
    int total;
    size_t errors;
    size_t warnings;
    size_t infos;
    const char *label;
} diag_score_t;

typedef struct string_list {
    char **items;
    size_t len;
    size_t cap;
} string_list_t;

typedef struct capture_options {
    output_format_t format;
    int redact;
    int include_diagnostics;
    FILE *out;
} capture_options_t;

typedef struct doctor_options {
    output_format_t format;
    int redact;
    FILE *out;
} doctor_options_t;

typedef struct run_options {
    const char *profile;
    const char *chdir_path;
    int dry_run;
    int print_env;
    int redact;
    string_list_t set_vars;
    string_list_t unset_vars;
} run_options_t;

typedef enum sandbox_engine {
    SANDBOX_ENGINE_AUTO,
    SANDBOX_ENGINE_NATIVE,
    SANDBOX_ENGINE_DOCKER,
    SANDBOX_ENGINE_LXC
} sandbox_engine_t;

typedef struct sandbox_options {
    sandbox_engine_t engine;
    const char *image;
    const char *container;
    const char *profile;
    const char *chdir_path;
    int no_network;
    int dry_run;
    int print_env;
    int redact;
    string_list_t set_vars;
    string_list_t unset_vars;
} sandbox_options_t;

typedef struct explain_entry {
    const char *name;
    const char *summary;
    const char *details;
    const char *risk;
} explain_entry_t;

extern char **environ;

void *xmalloc(size_t size);
void *xcalloc(size_t count, size_t size);
void *xrealloc(void *ptr, size_t size);
char *xstrdup(const char *s);
char *xstrndup(const char *s, size_t n);
int xasprintf(char **out, const char *fmt, ...);

int streq(const char *a, const char *b);
int starts_with(const char *s, const char *prefix);
int contains_char(const char *s, int ch);
char *trim_in_place(char *s);
char *uppercase_copy(const char *s);
int valid_env_name(const char *name);
int split_key_value(const char *text, char **key, char **value);
char *shell_quote(const char *value);
char *json_escape(const char *value);
char *dump_escape(const char *value);
int dump_unescape(const char *value, char **out);
const char *severity_name(diag_severity_t severity);
int write_file_atomic_like(const char *path, const char *text);

void string_list_init(string_list_t *list);
void string_list_append(string_list_t *list, const char *value);
void string_list_free(string_list_t *list);

void env_set_init(env_set_t *set);
void env_set_clear(env_set_t *set);
void env_set_free(env_set_t *set);
int env_set_add(env_set_t *set, const char *name, const char *value, int sensitive, int redacted);
int env_set_remove(env_set_t *set, const char *name);
env_entry_t *env_set_find(env_set_t *set, const char *name);
const env_entry_t *env_set_find_const(const env_set_t *set, const char *name);
const char *env_set_get(const env_set_t *set, const char *name);
void env_set_sort(env_set_t *set);
int env_set_from_environ(env_set_t *set);
char **env_set_to_environ(const env_set_t *set);
void envp_free(char **envp);
int env_name_is_sensitive(const char *name);
const char *display_env_value(const env_entry_t *entry, int redact);

void diag_list_init(diag_list_t *list);
void diag_list_add(diag_list_t *list, diag_severity_t severity, const char *id, const char *message, const char *detail);
void diag_list_free(diag_list_t *list);
size_t diag_list_count_severity(const diag_list_t *list, diag_severity_t severity);
void diagnostics_build(const env_set_t *set, diag_list_t *list);
diag_score_t diagnostics_score(const diag_list_t *list);

int report_capture(const env_set_t *set, const capture_options_t *options);
int report_doctor(const env_set_t *set, const diag_list_t *diagnostics, const doctor_options_t *options, int argc, char **argv);
int report_diff_files(const char *left_path, const char *right_path, int redact, FILE *out);
int load_dump_file(const char *path, env_set_t *set);
void print_env_text(const env_set_t *set, int redact, FILE *out);
void print_env_shell(const env_set_t *set, int redact, FILE *out);
void print_env_json_object(const env_set_t *set, const diag_list_t *diagnostics, int redact, FILE *out);
void print_diagnostics_text(const diag_list_t *diagnostics, FILE *out);
int explain_main(int argc, char **argv);

int run_main(int argc, char **argv);
int sandbox_main(int argc, char **argv);
void print_profiles(FILE *out);
int profile_build_env(const char *profile, env_set_t *set, char **error);
int execute_with_environment(const env_set_t *set, char **argv);

int command_resolve_report(const env_set_t *set, const char *command, FILE *out);
int command_resolve_json(const env_set_t *set, const char *command, FILE *out, int *first);

void print_program_title(FILE *out);
void print_command_title(FILE *out, const char *command);
void usage(FILE *out);
void command_usage(const char *command, FILE *out);

#endif
