# Project Layout

`envdiag` uses the same broad split as projects like curl: the tool lives in
`src/`, reusable internals live in `lib/`, docs live in `docs/`, and packaging
metadata stays out of the C code. Keep the C side clean, keep the distro side
in its own lane.

## Root

- `Makefile` builds, tests, installs, and cleans the project.
- `README.md` is the user side project overview.
- `COPYING` contains the MIT/Expat license text.
- `debian/` contains Debian packaging metadata.

## `src/`

`src/` contains the CLI program:

- `main.c` dispatches top level commands and parses command specific options.
- `title.c` prints the shared envdiag title line.
- `run.c` builds environment profiles and executes commands with `execve(2)`.
- `sandbox.c` runs commands through native namespaces, Docker, or LXC.
- `report.c` prints captures, diagnostics, diffs, JSON, shell exports, and
  command lookup reports.
- `explain.c` provides built in explanations for common environment variables.

Code in `src/` is allowed to know about terminal output, process exit status,
subcommand names, and CLI parsing. This is where CLI mess belongs.

## `lib/`

`lib/` contains internals that are reusable by multiple subcommands:

- `envdiag.h` is the internal project header.
- `envset.c` stores, sorts, updates, redacts, and serializes environments.
- `diagnostics.c` checks environment state for common failure causes.
- `util.c` contains allocation wrappers, quoting, escaping, parsing, and small
  helper routines.

Code in `lib/` should avoid CLI policy where possible. Keep it boring:
small data structures, clear ownership, and functions that another subcommand
can reuse without dragging the whole CLI along.

## `docs/`

`docs/` contains documentation that ships with the project:

- `envdiag.1` is the manual page installed as `envdiag(1)`.
- `PROJECT_LAYOUT.md` documents the repository structure.

## `tests/`

`tests/` contains runnable behavior tests.

The test suite is intentionally shell based so it can run in minimal Debian
build and autopkgtest environments without extra language runtimes.

## `debian/`

`debian/` contains package metadata for Debian builds.

This directory is separate from the C source. It controls how Debian builds and
installs the program, but package manager assumptions should not leak into the
core code.

Debian tools expect this directory to be named exactly `debian/` at the package
root. For an upstream release tarball intended for Debian sponsorship, the
maintainer may choose either to ship this directory upstream or keep it only in a
Debian packaging branch. The C source layout works either way.
