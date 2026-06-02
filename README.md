# envdiag

`envdiag` is a small Linux CLI tool for the annoying class of bugs
where the same command behaves differently depending on who launched it.

Use it when something works here but not there:

- interactive shell vs. `sudo`
- terminal vs. desktop launcher
- shell vs. `cron`
- shell vs. `systemd` service
- SSH session vs. local login
- maintainer script, hook, build job, or test runner vs. a normal shell

It is written in C, uses no vendored dependencies, and keeps the CLI side
separate from the reusable bits.

## Commands

### Capture the current environment

```sh
envdiag capture
envdiag capture --format json
envdiag capture --format shell
envdiag capture --format dump -o before.dump
```

The default output is for humans. The `dump` format is for `envdiag diff`;
it is deliberately boring so it can be parsed later without guessing.

By default envdiag redacts variables whose names look sensitive, such as names
containing `TOKEN`, `SECRET`, `PASSWORD`, `AUTH`, `COOKIE`, `PRIVATE_KEY`,
`ACCESS_KEY`, or `CLIENT_SECRET`.

Use `--no-redact` only when the output is staying on your machine. Env dumps
love to contain tokens right when you are about to paste logs in public. Oof.

### Diagnose the current environment

```sh
envdiag doctor
envdiag doctor sh make python3
envdiag doctor --json
```

The doctor command checks the usual suspects:

- missing, empty, relative, duplicate, not a directory, or world writable `PATH` entries
- missing or unusual `HOME`
- `PWD` mismatch with `getcwd(3)`
- missing or not executable `SHELL`
- missing locale variables
- broken `TMPDIR`
- suspicious `XDG_RUNTIME_DIR`
- spicy loader and language variables such as `LD_PRELOAD`, `LD_LIBRARY_PATH`, and `PYTHONPATH`
- proxy variables
- sudo, SSH, GUI session, and systemd launcher hints
- large environments that may approach `execve(2)` limits

Doctor also prints a total score out of 100. It is not science, just a quick
"how cooked is this env" number before you read every detail.

When command names are supplied, envdiag resolves them using the active `PATH`
and reports every executable match. If there are two `python3`s, you will see
the one that wins and the one waiting to ruin your afternoon.

### Compare two captures

```sh
envdiag capture --format dump -o shell.dump
sudo envdiag capture --format dump -o sudo.dump
envdiag diff shell.dump sudo.dump
```

`envdiag diff` reports added, removed, and changed environment variables. If a dump was created with redaction, the original sensitive value is not recoverable from the dump.

### Explain environment variables

```sh
envdiag explain PATH HOME XDG_RUNTIME_DIR
envdiag explain --no-current LD_PRELOAD
envdiag explain --json PATH
```

Without arguments, `envdiag explain` lists the variables it knows about.

### Run commands under profiles

```sh
envdiag run --profile cron --dry-run -- ./backup.sh
envdiag run --profile systemd --print-env -- /usr/bin/env
envdiag run --profile minimal --set FOO=bar -- /usr/bin/printenv FOO
```

Profiles are approximations. envdiag is not trying to become cron, systemd, or
sudo. It builds a close enough env so you can repro the bug shape without
editing real jobs or units first.

- `current`: copy the current process environment
- `clean`: login style basics
- `login`: clean plus common desktop and SSH session variables
- `cron`: `SHELL=/bin/sh`, `HOME`, `LOGNAME`, `USER`, and `PATH=/usr/bin:/bin`
- `systemd`: service style identity, `PATH`, locale, and inherited systemd markers
- `minimal`: only `PATH=/usr/bin:/bin` and `LANG=C.UTF-8`
- `sudo_reset`: sudo `env_reset` style, secure `PATH`, preserved `TERM` and locale

The `run` command uses `execve(2)` with the constructed environment. If the command name does not contain a slash, envdiag searches the profile's `PATH`.

### Run commands in a sandbox

```sh
envdiag sandbox --dry-run -- /usr/bin/env
envdiag sandbox --engine native --no-network -- /bin/sh -c 'hostname; env'
envdiag sandbox --engine docker --image debian:trixie -- /bin/sh -c 'env | sort'
envdiag sandbox --engine lxc --container mybox -- /bin/sh -lc 'env'
```

Sandbox mode builds the same kind of env as `envdiag run`, then asks an engine
to run the command somewhere more boxed in.

- `auto`: Docker if `--image` is set, LXC if `--container` is set, otherwise native
- `native`: Linux namespaces for mounts, IPC, hostname, and optionally network
- `docker`: `docker run --rm -i`, using the image you pass with `--image`
- `lxc`: `lxc exec` into an existing container from `--container`

Native mode is namespace mode, not a full VM. It can fail if the kernel,
container host, or permissions say no. Docker and LXC need their tools already
installed and working. `--no-network` works for native and Docker; envdiag
rejects it for LXC because `lxc exec` cannot change networking on a container
that is already running.

## Build

```sh
make
make check
sudo make install
```

Override installation paths with the usual variables:

```sh
make PREFIX=/usr
make DESTDIR="$PWD/pkg" PREFIX=/usr install
```

## Source layout

- `src/`: CLI side and subcommands
- `lib/`: reusable environment model, diagnostics, escaping, and utility code
- `docs/`: manual page and project documentation
- `tests/`: test runner and behavior checks
- `debian/`: Debian package metadata

## License

MIT/Expat. See `COPYING`.
