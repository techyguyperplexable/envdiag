#include "envdiag.h"

#include <stdlib.h>
#include <string.h>

static void env_entry_free(env_entry_t *entry)
{
    if (entry == NULL)
        return;

    free(entry->name);
    free(entry->value);
    entry->name = NULL;
    entry->value = NULL;
    entry->sensitive = 0;
    entry->redacted = 0;
}

void env_set_init(env_set_t *set)
{
    set->entries = NULL;
    set->len = 0;
    set->cap = 0;
}

void env_set_clear(env_set_t *set)
{
    size_t i;

    if (set == NULL)
        return;

    for (i = 0; i < set->len; i++)
        env_entry_free(&set->entries[i]);

    set->len = 0;
}

void env_set_free(env_set_t *set)
{
    if (set == NULL)
        return;

    env_set_clear(set);
    free(set->entries);
    set->entries = NULL;
    set->cap = 0;
}

env_entry_t *env_set_find(env_set_t *set, const char *name)
{
    size_t i;

    if (set == NULL || name == NULL)
        return NULL;

    for (i = 0; i < set->len; i++) {
        if (streq(set->entries[i].name, name))
            return &set->entries[i];
    }

    return NULL;
}

const env_entry_t *env_set_find_const(const env_set_t *set, const char *name)
{
    size_t i;

    if (set == NULL || name == NULL)
        return NULL;

    for (i = 0; i < set->len; i++) {
        if (streq(set->entries[i].name, name))
            return &set->entries[i];
    }

    return NULL;
}

const char *env_set_get(const env_set_t *set, const char *name)
{
    const env_entry_t *entry;

    entry = env_set_find_const(set, name);
    if (entry == NULL)
        return NULL;

    return entry->value;
}

int env_set_add(env_set_t *set, const char *name, const char *value, int sensitive, int redacted)
{
    env_entry_t *entry;

    /*
     * Copy here, free here. Boring ownership now, less segfault archaeology
     * later.
     */
    if (set == NULL || !valid_env_name(name))
        return -1;

    entry = env_set_find(set, name);
    if (entry != NULL) {
        free(entry->value);
        entry->value = xstrdup(value == NULL ? "" : value);
        entry->sensitive = sensitive || env_name_is_sensitive(name);
        entry->redacted = redacted;
        return 0;
    }

    if (set->len == set->cap) {
        size_t new_cap = set->cap == 0 ? 32 : set->cap * 2;

        set->entries = xrealloc(set->entries, new_cap * sizeof(set->entries[0]));
        set->cap = new_cap;
    }

    entry = &set->entries[set->len++];
    entry->name = xstrdup(name);
    entry->value = xstrdup(value == NULL ? "" : value);
    entry->sensitive = sensitive || env_name_is_sensitive(name);
    entry->redacted = redacted;

    return 0;
}

int env_set_remove(env_set_t *set, const char *name)
{
    size_t i;

    if (set == NULL || name == NULL)
        return -1;

    for (i = 0; i < set->len; i++) {
        if (streq(set->entries[i].name, name)) {
            env_entry_free(&set->entries[i]);
            if (i + 1 < set->len)
                memmove(&set->entries[i], &set->entries[i + 1], (set->len - i - 1) * sizeof(set->entries[0]));
            set->len--;
            return 0;
        }
    }

    return 0;
}

static int env_entry_compare(const void *a, const void *b)
{
    const env_entry_t *ea = a;
    const env_entry_t *eb = b;

    return strcmp(ea->name, eb->name);
}

void env_set_sort(env_set_t *set)
{
    if (set == NULL || set->len < 2)
        return;

    qsort(set->entries, set->len, sizeof(set->entries[0]), env_entry_compare);
}

int env_set_from_environ(env_set_t *set)
{
    char **ep;

    if (set == NULL)
        return -1;

    for (ep = environ; ep != NULL && *ep != NULL; ep++) {
        char *name = NULL;
        char *value = NULL;

        if (split_key_value(*ep, &name, &value) != 0)
            continue;

        if (env_set_add(set, name, value, env_name_is_sensitive(name), 0) != 0) {
            free(name);
            free(value);
            return -1;
        }

        free(name);
        free(value);
    }

    return 0;
}

char **env_set_to_environ(const env_set_t *set)
{
    char **envp;
    size_t i;

    if (set == NULL)
        return NULL;

    envp = xcalloc(set->len + 1, sizeof(envp[0]));

    for (i = 0; i < set->len; i++) {
        if (xasprintf(&envp[i], "%s=%s", set->entries[i].name, set->entries[i].value) < 0) {
            envp_free(envp);
            return NULL;
        }
    }

    envp[set->len] = NULL;
    return envp;
}

void envp_free(char **envp)
{
    size_t i;

    if (envp == NULL)
        return;

    for (i = 0; envp[i] != NULL; i++)
        free(envp[i]);

    free(envp);
}

static int sensitive_contains_token(const char *upper, const char *token)
{
    const char *found;
    size_t token_len;

    token_len = strlen(token);
    found = upper;

    while ((found = strstr(found, token)) != NULL) {
        char before = found == upper ? '\0' : found[-1];
        char after = found[token_len];
        int before_boundary = before == '\0' || before == '_' || before == '-' || before == '.';
        int after_boundary = after == '\0' || after == '_' || after == '-' || after == '.';

        if (before_boundary || after_boundary)
            return 1;

        found += token_len;
    }

    return 0;
}

int env_name_is_sensitive(const char *name)
{
    char *upper;
    int sensitive;

    /*
     * Very hacky, how boom. Name based secret checks are guesses, so be
     * paranoid. False hit is meh, leaked token on Telegram is pain.
     */
    if (name == NULL)
        return 0;

    upper = uppercase_copy(name);
    sensitive = 0;

    if (strstr(upper, "PASSWORD") != NULL ||
        strstr(upper, "PASSWD") != NULL ||
        sensitive_contains_token(upper, "PASS") ||
        sensitive_contains_token(upper, "SECRET") ||
        sensitive_contains_token(upper, "TOKEN") ||
        sensitive_contains_token(upper, "AUTH") ||
        strstr(upper, "CREDENTIAL") != NULL ||
        sensitive_contains_token(upper, "COOKIE") ||
        strstr(upper, "PRIVATE_KEY") != NULL ||
        strstr(upper, "ACCESS_KEY") != NULL ||
        strstr(upper, "API_KEY") != NULL ||
        strstr(upper, "CLIENT_SECRET") != NULL ||
        sensitive_contains_token(upper, "SESSION") ||
        sensitive_contains_token(upper, "JWT"))
        sensitive = 1;

    if (streq(upper, "PATH") || streq(upper, "MANPATH") || streq(upper, "INFOPATH"))
        sensitive = 0;

    free(upper);
    return sensitive;
}

const char *display_env_value(const env_entry_t *entry, int redact)
{
    if (entry == NULL)
        return "";

    if (redact && entry->sensitive)
        return "<redacted>";

    return entry->value == NULL ? "" : entry->value;
}
