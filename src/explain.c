#include "envdiag.h"

#include <stdlib.h>
#include <string.h>

static const explain_entry_t explanations[] = {
    /*
     * Just enough notes for the terminal vs service headache.
     */
    {
        "PATH",
        "Command search path, split by colons.",
        "When a command name does not contain '/', shells and execvp style launchers search PATH from left to right. Empty parts mean the current dir. Yep, current dir can join the party.",
        "Relative, missing, duplicate, or world writable PATH entries can make the wrong binary win. That is usually the whole bug."
    },
    {
        "HOME",
        "User home directory.",
        "Many programs use HOME for config, caches, credentials, state, and default paths.",
        "If HOME is unset, empty, missing, or owned by a different user, tools may read the wrong config or fail in a very bruh way."
    },
    {
        "SHELL",
        "Preferred interactive shell.",
        "SHELL is often set by login sessions and used by tools that need to spawn an interactive command language.",
        "Services, cron jobs, and sudo environments may omit SHELL or set it differently from your login shell."
    },
    {
        "USER",
        "Current user name.",
        "USER is the usual user name variable. It is not authority; the kernel uid is.",
        "USER can be stale after sudo, su, setuid helpers, or hand made environments."
    },
    {
        "LOGNAME",
        "Login user name.",
        "LOGNAME traditionally records the login account name. Some cron style envs set LOGNAME instead of USER.",
        "LOGNAME can disagree with USER or the kernel uid after privilege transitions."
    },
    {
        "PWD",
        "Shell maintained current directory.",
        "PWD records the shell's view of the current directory and may preserve symlink spelling.",
        "PWD can differ from getcwd(3), especially after directory renames, symlink traversal, or manual environment changes."
    },
    {
        "OLDPWD",
        "Previous shell directory.",
        "Shells update OLDPWD for 'cd -' style navigation. It is usually irrelevant to services and batch jobs.",
        "Programs should not rely on OLDPWD for correctness."
    },
    {
        "LANG",
        "Default locale.",
        "LANG selects language, character encoding, collation, and formatting when more specific LC_* variables are not set.",
        "Different LANG values can change sorting, parsing, Unicode behavior, and translated output."
    },
    {
        "LC_ALL",
        "Locale override.",
        "LC_ALL overrides LANG and the other LC_* categories.",
        "A forgotten LC_ALL can make a command behave differently from the surrounding desktop, shell, cron job, or service."
    },
    {
        "LC_CTYPE",
        "Character classification and encoding locale.",
        "LC_CTYPE affects byte to character conversion, Unicode handling, and what counts as printable or alphabetic.",
        "If LC_CTYPE is C or unset, tools may treat non ASCII input differently."
    },
    {
        "TERM",
        "Terminal capability name.",
        "TERM tells terminal aware programs which escape sequences and capabilities are available.",
        "A wrong TERM can break colors, full screen interfaces, key handling, and cursor movement."
    },
    {
        "TMPDIR",
        "Preferred temporary directory.",
        "Programs that honor TMPDIR create temporary files under this directory instead of /tmp.",
        "If TMPDIR is missing, unwritable, or points to an unsafe location, programs may fail or expose temporary data."
    },
    {
        "XDG_RUNTIME_DIR",
        "Per user runtime directory.",
        "XDG_RUNTIME_DIR is used for sockets and other runtime files. It is expected to be owned by the user and mode 0700.",
        "Wrong ownership or permissions can break desktop sessions, audio, D Bus, Wayland, and systemd user services."
    },
    {
        "XDG_CONFIG_HOME",
        "Base directory for user configuration.",
        "XDG aware programs use XDG_CONFIG_HOME instead of ~/.config when it is set.",
        "A changed value can make programs ignore your usual configuration."
    },
    {
        "XDG_CACHE_HOME",
        "Base directory for user cache files.",
        "XDG aware programs use XDG_CACHE_HOME instead of ~/.cache when it is set.",
        "A changed value can affect performance, storage use, and cache invalidation."
    },
    {
        "XDG_DATA_HOME",
        "Base directory for user data files.",
        "XDG aware programs use XDG_DATA_HOME instead of ~/.local/share when it is set.",
        "A changed value can hide app data, desktop files, icons, and other per user stuff."
    },
    {
        "XDG_STATE_HOME",
        "Base directory for user state files.",
        "XDG aware programs use XDG_STATE_HOME instead of ~/.local/state when it is set.",
        "A changed value can move logs, history, and stateful data away from the expected location."
    },
    {
        "DISPLAY",
        "X11 display endpoint.",
        "DISPLAY tells X11 clients which display server to connect to.",
        "Unset or stale DISPLAY values are common when GUI commands are launched from cron, sudo, SSH, or systemd units."
    },
    {
        "WAYLAND_DISPLAY",
        "Wayland display socket name.",
        "Wayland clients combine WAYLAND_DISPLAY with XDG_RUNTIME_DIR to locate the compositor socket.",
        "A missing or stale value can prevent GUI programs from starting in Wayland sessions."
    },
    {
        "DBUS_SESSION_BUS_ADDRESS",
        "D Bus session bus address.",
        "Desktop programs use the session bus for portals, notifications, settings, secrets, and application coordination.",
        "Services or sudo shells often lack the right session bus address."
    },
    {
        "SSH_AUTH_SOCK",
        "SSH agent socket path.",
        "SSH clients use SSH_AUTH_SOCK to find an agent that can sign authentication challenges.",
        "A stale socket path causes public key auth failures even when keys are loaded in another session."
    },
    {
        "SSH_CONNECTION",
        "SSH connection tuple.",
        "OpenSSH sets SSH_CONNECTION to client address, client port, server address, and server port.",
        "Scripts sometimes use it to detect remote sessions, but it is environment data and can be forged."
    },
    {
        "SUDO_USER",
        "Original user name recorded by sudo.",
        "sudo sets SUDO_USER to the invoking user when policy allows it.",
        "It can help diagnose privilege transitions, but it should not be used as an authorization source."
    },
    {
        "SUDO_UID",
        "Original user uid recorded by sudo.",
        "sudo sets SUDO_UID to the numeric uid of the invoking user.",
        "It can disagree with USER, LOGNAME, HOME, and the current kernel uid."
    },
    {
        "SUDO_GID",
        "Original group id recorded by sudo.",
        "sudo sets SUDO_GID to the numeric primary gid of the invoking user.",
        "It is diagnostic context, not proof of authorization."
    },
    {
        "INVOCATION_ID",
        "systemd unit invocation id.",
        "systemd sets INVOCATION_ID for many service processes so logs can be correlated to one unit start.",
        "Presence of this variable is a useful hint that environment came from a systemd unit."
    },
    {
        "JOURNAL_STREAM",
        "systemd journal stream descriptor marker.",
        "systemd may set JOURNAL_STREAM for services whose stdout or stderr is connected to the journal.",
        "It is useful context when diagnosing why output differs between terminal runs and service runs."
    },
    {
        "SYSTEMD_EXEC_PID",
        "systemd main exec pid marker.",
        "systemd sets SYSTEMD_EXEC_PID for processes it starts in some unit execution contexts.",
        "It hints that the process was launched by systemd rather than by an interactive shell."
    },
    {
        "LD_PRELOAD",
        "Dynamic loader preload list.",
        "The dynamic loader loads these shared objects before normal dependencies for dynamically linked programs.",
        "LD_PRELOAD can completely change program behavior. Ngl, this is one of the spiciest env vars."
    },
    {
        "LD_LIBRARY_PATH",
        "Dynamic library search path.",
        "The dynamic loader searches LD_LIBRARY_PATH before standard library directories for many dynamically linked programs.",
        "It can make a command use different shared libraries than it would under cron, systemd, sudo, or a clean shell."
    },
    {
        "PYTHONPATH",
        "Python import search path extension.",
        "Python prepends PYTHONPATH entries to sys.path.",
        "A set PYTHONPATH can shadow system modules and make scripts work in one environment but fail elsewhere."
    },
    {
        "PERL5LIB",
        "Perl module search path extension.",
        "Perl adds PERL5LIB entries to its module include path.",
        "A set PERL5LIB can shadow packaged modules or make scripts depend on user local code."
    },
    {
        "RUBYLIB",
        "Ruby library search path extension.",
        "Ruby adds RUBYLIB entries to its library load path.",
        "A set RUBYLIB can change which Ruby code a command loads."
    },
    {
        "NODE_PATH",
        "Node.js module search path extension.",
        "Node.js can use NODE_PATH as an additional module search path.",
        "A set NODE_PATH can make JavaScript tools depend on modules outside their declared project."
    },
    {
        "GIT_DIR",
        "Git repository directory override.",
        "GIT_DIR tells Git where to find repository metadata instead of discovering .git from the working tree.",
        "A stale GIT_DIR can make Git commands operate on the wrong repository."
    },
    {
        "GIT_WORK_TREE",
        "Git work tree override.",
        "GIT_WORK_TREE tells Git which working tree to pair with GIT_DIR.",
        "A stale value can cause destructive Git operations to target unexpected files."
    },
    {
        "http_proxy",
        "HTTP proxy URL.",
        "Many CLI network clients honor http_proxy for plain HTTP requests.",
        "Proxy variables can explain why network access differs between shells, services, sudo, and package hooks."
    },
    {
        "https_proxy",
        "HTTPS proxy URL.",
        "Many CLI network clients honor https_proxy for HTTPS requests.",
        "Proxy variables can leak credentials in bug reports if the proxy URL contains user info."
    },
    {
        "HTTP_PROXY",
        "Uppercase HTTP proxy URL.",
        "Some tools honor HTTP_PROXY, while others intentionally ignore it in CGI style contexts for security reasons.",
        "Mixed lowercase and uppercase proxy variables can cause tool specific behavior."
    },
    {
        "HTTPS_PROXY",
        "Uppercase HTTPS proxy URL.",
        "Some tools honor HTTPS_PROXY in addition to https_proxy.",
        "Mixed lowercase and uppercase proxy variables can cause tool specific behavior."
    },
    {
        "NO_PROXY",
        "Proxy bypass list.",
        "NO_PROXY lists hosts, domains, or address patterns that should bypass configured proxies.",
        "Syntax varies across tools, so the same value can be interpreted differently."
    }
};

static size_t explanations_len(void)
{
    return sizeof(explanations) / sizeof(explanations[0]);
}

static const explain_entry_t *find_explanation(const char *name)
{
    size_t i;

    for (i = 0; i < explanations_len(); i++) {
        if (streq(explanations[i].name, name))
            return &explanations[i];
    }

    return NULL;
}

static void list_known_variables(FILE *out)
{
    size_t i;

    fprintf(out, "Known variables:\n");
    for (i = 0; i < explanations_len(); i++)
        fprintf(out, "  %-24s %s\n", explanations[i].name, explanations[i].summary);
    fprintf(out, "\nUse 'envdiag explain NAME' for details.\n");
}

static void explain_unknown(const char *name, int show_current, FILE *out)
{
    const char *value;

    fprintf(out, "%s\n", name);
    fprintf(out, "  summary: no built in explanation is available\n");

    if (env_name_is_sensitive(name))
        fprintf(out, "  note: the name matches envdiag's sensitive variable patterns\n");

    if (show_current) {
        value = getenv(name);
        if (value == NULL)
            fprintf(out, "  current: <unset>\n");
        else if (env_name_is_sensitive(name))
            fprintf(out, "  current: <redacted>\n");
        else
            fprintf(out, "  current: %s\n", value);
    }

    fprintf(out, "\n");
}

static void explain_text(const explain_entry_t *entry, int show_current, FILE *out)
{
    const char *value;

    fprintf(out, "%s\n", entry->name);
    fprintf(out, "  summary: %s\n", entry->summary);
    fprintf(out, "  details: %s\n", entry->details);
    fprintf(out, "  risk: %s\n", entry->risk);

    if (show_current) {
        value = getenv(entry->name);
        if (value == NULL)
            fprintf(out, "  current: <unset>\n");
        else if (env_name_is_sensitive(entry->name))
            fprintf(out, "  current: <redacted>\n");
        else
            fprintf(out, "  current: %s\n", value);
    }

    fprintf(out, "\n");
}

static void explain_json_one(const char *name, const explain_entry_t *entry, int show_current, FILE *out)
{
    char *name_json = json_escape(name);
    char *summary_json;
    char *details_json;
    char *risk_json;
    const char *value;

    if (entry != NULL) {
        summary_json = json_escape(entry->summary);
        details_json = json_escape(entry->details);
        risk_json = json_escape(entry->risk);
    } else {
        summary_json = json_escape("no built in explanation is available");
        details_json = json_escape("");
        risk_json = json_escape(env_name_is_sensitive(name) ? "the name matches envdiag's sensitive variable patterns" : "");
    }

    fprintf(out, "{\"name\": %s, \"known\": %s, \"summary\": %s, \"details\": %s, \"risk\": %s",
            name_json,
            entry != NULL ? "true" : "false",
            summary_json,
            details_json,
            risk_json);

    if (show_current) {
        value = getenv(name);
        if (value == NULL) {
            fprintf(out, ", \"current_set\": false, \"current\": null");
        } else if (env_name_is_sensitive(name)) {
            char *redacted_json = json_escape("<redacted>");

            fprintf(out, ", \"current_set\": true, \"current\": %s, \"redacted\": true", redacted_json);
            free(redacted_json);
        } else {
            char *value_json = json_escape(value);

            fprintf(out, ", \"current_set\": true, \"current\": %s, \"redacted\": false", value_json);
            free(value_json);
        }
    }

    fprintf(out, "}");

    free(name_json);
    free(summary_json);
    free(details_json);
    free(risk_json);
}

static int explain_json(int argc, char **argv, int show_current, FILE *out)
{
    int i;

    fprintf(out, "{\n");
    fprintf(out, "  \"variables\": [\n");

    if (argc == 0) {
        size_t j;

        for (j = 0; j < explanations_len(); j++) {
            fprintf(out, "    ");
            explain_json_one(explanations[j].name, &explanations[j], show_current, out);
            fprintf(out, "%s\n", j + 1 == explanations_len() ? "" : ",");
        }
    } else {
        for (i = 0; i < argc; i++) {
            const explain_entry_t *entry = find_explanation(argv[i]);

            fprintf(out, "    ");
            explain_json_one(argv[i], entry, show_current, out);
            fprintf(out, "%s\n", i + 1 == argc ? "" : ",");
        }
    }

    fprintf(out, "  ]\n");
    fprintf(out, "}\n");
    return ferror(out) ? 1 : 0;
}

int explain_main(int argc, char **argv)
{
    int show_current = 1;
    int json = 0;
    int i;
    int first_name;

    first_name = 0;
    for (i = 0; i < argc; i++) {
        if (streq(argv[i], "--no-current")) {
            show_current = 0;
            first_name++;
        } else if (streq(argv[i], "--current")) {
            show_current = 1;
            first_name++;
        } else if (streq(argv[i], "--json")) {
            json = 1;
            first_name++;
        } else if (streq(argv[i], "-h") || streq(argv[i], "--help")) {
            command_usage("explain", stdout);
            return 0;
        } else {
            break;
        }
    }

    argc -= first_name;
    argv += first_name;

    if (json)
        return explain_json(argc, argv, show_current, stdout);

    if (argc == 0) {
        list_known_variables(stdout);
        return 0;
    }

    for (i = 0; i < argc; i++) {
        const explain_entry_t *entry = find_explanation(argv[i]);

        if (entry == NULL)
            explain_unknown(argv[i], show_current, stdout);
        else
            explain_text(entry, show_current, stdout);
    }

    return ferror(stdout) ? 1 : 0;
}
