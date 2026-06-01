#include "envdiag.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/*
 * malloc failed means the box is already sad. Bail loud.
 */

void *xmalloc(size_t size)
{
    void *ptr;

    if (size == 0)
        size = 1;

    ptr = malloc(size);
    if (ptr == NULL) {
        fprintf(stderr, "envdiag: out of memory\n");
        exit(2);
    }

    return ptr;
}

void *xcalloc(size_t count, size_t size)
{
    void *ptr;

    if (count == 0 || size == 0) {
        count = 1;
        size = 1;
    }

    ptr = calloc(count, size);
    if (ptr == NULL) {
        fprintf(stderr, "envdiag: out of memory\n");
        exit(2);
    }

    return ptr;
}

void *xrealloc(void *ptr, size_t size)
{
    void *new_ptr;

    if (size == 0)
        size = 1;

    new_ptr = realloc(ptr, size);
    if (new_ptr == NULL) {
        fprintf(stderr, "envdiag: out of memory\n");
        exit(2);
    }

    return new_ptr;
}

char *xstrdup(const char *s)
{
    char *copy;

    if (s == NULL)
        s = "";

    copy = strdup(s);
    if (copy == NULL) {
        fprintf(stderr, "envdiag: out of memory\n");
        exit(2);
    }

    return copy;
}

char *xstrndup(const char *s, size_t n)
{
    char *copy;
    size_t len;

    if (s == NULL)
        s = "";

    len = strnlen(s, n);
    copy = xmalloc(len + 1);
    memcpy(copy, s, len);
    copy[len] = '\0';

    return copy;
}

int xasprintf(char **out, const char *fmt, ...)
{
    va_list ap;
    int ret;

    va_start(ap, fmt);
    ret = vasprintf(out, fmt, ap);
    va_end(ap);

    if (ret < 0 || *out == NULL) {
        fprintf(stderr, "envdiag: out of memory\n");
        exit(2);
    }

    return ret;
}

int streq(const char *a, const char *b)
{
    if (a == NULL || b == NULL)
        return 0;
    return strcmp(a, b) == 0;
}

int starts_with(const char *s, const char *prefix)
{
    size_t prefix_len;

    if (s == NULL || prefix == NULL)
        return 0;

    prefix_len = strlen(prefix);
    return strncmp(s, prefix, prefix_len) == 0;
}

int contains_char(const char *s, int ch)
{
    if (s == NULL)
        return 0;
    return strchr(s, ch) != NULL;
}

char *trim_in_place(char *s)
{
    char *end;

    if (s == NULL)
        return NULL;

    while (*s != '\0' && isspace((unsigned char)*s))
        s++;

    if (*s == '\0')
        return s;

    end = s + strlen(s) - 1;
    while (end > s && isspace((unsigned char)*end)) {
        *end = '\0';
        end--;
    }

    return s;
}

char *uppercase_copy(const char *s)
{
    char *copy;
    size_t i;

    copy = xstrdup(s == NULL ? "" : s);
    for (i = 0; copy[i] != '\0'; i++)
        copy[i] = (char)toupper((unsigned char)copy[i]);

    return copy;
}

int valid_env_name(const char *name)
{
    size_t i;

    if (name == NULL || name[0] == '\0')
        return 0;

    if (!(isalpha((unsigned char)name[0]) || name[0] == '_'))
        return 0;

    for (i = 1; name[i] != '\0'; i++) {
        if (!(isalnum((unsigned char)name[i]) || name[i] == '_'))
            return 0;
    }

    return 1;
}

int split_key_value(const char *text, char **key, char **value)
{
    const char *eq;

    *key = NULL;
    *value = NULL;

    if (text == NULL)
        return -1;

    eq = strchr(text, '=');
    if (eq == NULL)
        return -1;

    *key = xstrndup(text, (size_t)(eq - text));
    *value = xstrdup(eq + 1);

    if (!valid_env_name(*key)) {
        free(*key);
        free(*value);
        *key = NULL;
        *value = NULL;
        return -1;
    }

    return 0;
}

char *shell_quote(const char *value)
{
    size_t len;
    size_t i;
    size_t out_len;
    char *out;
    size_t j;

    /*
     * Shell quoting is pain. Keep it tiny and do the old '\'' dance.
     */
    if (value == NULL)
        value = "";

    len = strlen(value);
    out_len = 2;

    for (i = 0; i < len; i++) {
        if (value[i] == '\'')
            out_len += 4;
        else
            out_len++;
    }

    out = xmalloc(out_len + 1);
    j = 0;
    out[j++] = '\'';

    for (i = 0; i < len; i++) {
        if (value[i] == '\'') {
            out[j++] = '\'';
            out[j++] = '\\';
            out[j++] = '\'';
            out[j++] = '\'';
        } else {
            out[j++] = value[i];
        }
    }

    out[j++] = '\'';
    out[j] = '\0';

    return out;
}

char *json_escape(const char *value)
{
    size_t len;
    size_t i;
    size_t out_len;
    char *out;
    size_t j;

    if (value == NULL)
        value = "";

    len = strlen(value);
    out_len = 2;

    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)value[i];

        switch (c) {
        case '"':
        case '\\':
        case '\b':
        case '\f':
        case '\n':
        case '\r':
        case '\t':
            out_len += 2;
            break;
        default:
            if (c < 0x20)
                out_len += 6;
            else
                out_len++;
            break;
        }
    }

    out = xmalloc(out_len + 1);
    j = 0;
    out[j++] = '"';

    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)value[i];

        switch (c) {
        case '"':
            out[j++] = '\\';
            out[j++] = '"';
            break;
        case '\\':
            out[j++] = '\\';
            out[j++] = '\\';
            break;
        case '\b':
            out[j++] = '\\';
            out[j++] = 'b';
            break;
        case '\f':
            out[j++] = '\\';
            out[j++] = 'f';
            break;
        case '\n':
            out[j++] = '\\';
            out[j++] = 'n';
            break;
        case '\r':
            out[j++] = '\\';
            out[j++] = 'r';
            break;
        case '\t':
            out[j++] = '\\';
            out[j++] = 't';
            break;
        default:
            if (c < 0x20) {
                static const char hex[] = "0123456789abcdef";

                out[j++] = '\\';
                out[j++] = 'u';
                out[j++] = '0';
                out[j++] = '0';
                out[j++] = hex[(c >> 4) & 0x0f];
                out[j++] = hex[c & 0x0f];
            } else {
                out[j++] = (char)c;
            }
            break;
        }
    }

    out[j++] = '"';
    out[j] = '\0';

    return out;
}

char *dump_escape(const char *value)
{
    size_t len;
    size_t i;
    size_t out_len;
    char *out;
    size_t j;

    /*
     * Tabs plus escaped junk. Ugly, diffable, good enough.
     */
    if (value == NULL)
        value = "";

    len = strlen(value);
    out_len = 0;

    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)value[i];

        if (c == '\\' || c == '\n' || c == '\r' || c == '\t')
            out_len += 2;
        else if (c < 0x20 || c == 0x7f)
            out_len += 4;
        else
            out_len++;
    }

    out = xmalloc(out_len + 1);
    j = 0;

    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)value[i];

        switch (c) {
        case '\\':
            out[j++] = '\\';
            out[j++] = '\\';
            break;
        case '\n':
            out[j++] = '\\';
            out[j++] = 'n';
            break;
        case '\r':
            out[j++] = '\\';
            out[j++] = 'r';
            break;
        case '\t':
            out[j++] = '\\';
            out[j++] = 't';
            break;
        default:
            if (c < 0x20 || c == 0x7f) {
                static const char hex[] = "0123456789abcdef";

                out[j++] = '\\';
                out[j++] = 'x';
                out[j++] = hex[(c >> 4) & 0x0f];
                out[j++] = hex[c & 0x0f];
            } else {
                out[j++] = (char)c;
            }
            break;
        }
    }

    out[j] = '\0';
    return out;
}

static int hex_value(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

int dump_unescape(const char *value, char **out)
{
    size_t len;
    char *buf;
    size_t i;
    size_t j;

    if (value == NULL)
        value = "";

    len = strlen(value);
    buf = xmalloc(len + 1);
    i = 0;
    j = 0;

    while (i < len) {
        if (value[i] != '\\') {
            buf[j++] = value[i++];
            continue;
        }

        i++;
        if (i >= len) {
            free(buf);
            return -1;
        }

        switch (value[i]) {
        case '\\':
            buf[j++] = '\\';
            i++;
            break;
        case 'n':
            buf[j++] = '\n';
            i++;
            break;
        case 'r':
            buf[j++] = '\r';
            i++;
            break;
        case 't':
            buf[j++] = '\t';
            i++;
            break;
        case 'x':
            if (i + 2 >= len || hex_value(value[i + 1]) < 0 || hex_value(value[i + 2]) < 0) {
                free(buf);
                return -1;
            }
            buf[j++] = (char)((hex_value(value[i + 1]) << 4) | hex_value(value[i + 2]));
            i += 3;
            break;
        default:
            free(buf);
            return -1;
        }
    }

    buf[j] = '\0';
    *out = buf;
    return 0;
}

const char *severity_name(diag_severity_t severity)
{
    switch (severity) {
    case DIAG_INFO:
        return "info";
    case DIAG_WARNING:
        return "warning";
    case DIAG_ERROR:
        return "error";
    }

    return "unknown";
}

int write_file_atomic_like(const char *path, const char *text)
{
    FILE *fp;

    fp = fopen(path, "w");
    if (fp == NULL)
        return -1;

    if (fputs(text, fp) == EOF) {
        int saved_errno = errno;

        fclose(fp);
        errno = saved_errno;
        return -1;
    }

    if (fclose(fp) != 0)
        return -1;

    return 0;
}

void string_list_init(string_list_t *list)
{
    list->items = NULL;
    list->len = 0;
    list->cap = 0;
}

void string_list_append(string_list_t *list, const char *value)
{
    if (list->len == list->cap) {
        size_t new_cap = list->cap == 0 ? 8 : list->cap * 2;

        list->items = xrealloc(list->items, new_cap * sizeof(list->items[0]));
        list->cap = new_cap;
    }

    list->items[list->len++] = xstrdup(value);
}

void string_list_free(string_list_t *list)
{
    size_t i;

    if (list == NULL)
        return;

    for (i = 0; i < list->len; i++)
        free(list->items[i]);

    free(list->items);
    list->items = NULL;
    list->len = 0;
    list->cap = 0;
}
