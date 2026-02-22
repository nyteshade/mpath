# mpath

A CLI utility for managing your shell's `PATH` variable. Query, list, add, remove, and clean up PATH entries with colorful terminal output.

Single-file C program. No dependencies beyond POSIX. Builds with any C89 compiler.

## Build

```sh
make
```

Optionally install system-wide:

```sh
make install            # default: /usr/local/bin
make install PREFIX=~/.local
```

## How it works

`mpath` cannot modify the calling shell's environment directly (no program can), so mutating commands (`add`, `remove`, `trim`) print the **new PATH string to stdout**. You capture it in your shell:

```sh
PATH=$(mpath add .)
PATH=$(mpath remove /old/dir)
PATH=$(mpath trim)
```

Informational output (status messages, listings, help) goes to **stderr**, so it never contaminates the captured PATH. This means `PATH=$(mpath add .)` just works -- you see the status message in your terminal while the PATH value is cleanly captured.

## Commands

### `mpath ls`

List all PATH entries. Default is multi-column layout sized to terminal width.

```sh
mpath ls            # multi-column (like ls)
mpath ls -1         # one entry per line
mpath ls -l         # long format: index + existence indicator
mpath ls -r         # grouped by common prefix, relative paths
```

Non-existent directories are shown dim with strikethrough.

The `-r` (relative) mode groups entries under shared prefixes like `~` or `/opt/homebrew`, displaying shorter relative paths in columns beneath bold blue headings. This makes large PATHs scannable at a glance.

Output is paged through `$PAGER` (default: `less -R`) when it exceeds terminal height.

### `mpath has <dir>`

Check if a directory is in PATH.

```sh
mpath has /usr/bin       # prints "yes" or "no" to stderr
echo $?                  # exit code: 0 = found, 1 = not found
```

Useful in scripts:

```sh
mpath -q has ~/.local/bin || PATH=$(mpath add ~/.local/bin)
```

### `mpath add <dir>`

Append a directory to PATH. Resolves relative paths and `~`. If already present, prints the current PATH unchanged.

```sh
PATH=$(mpath add .)
PATH=$(mpath add ~/bin)
```

**stdout:** new PATH string
**stderr:** `added /absolute/path` or `already in PATH: /absolute/path`

### `mpath remove <dir>`

Remove all occurrences of a directory from PATH. Resolves the argument the same way `add` does.

```sh
PATH=$(mpath remove /old/dir)
```

**stdout:** new PATH string
**stderr:** `removed /absolute/path` or `not in PATH: /absolute/path`

### `mpath trim`

Remove non-existent directories and duplicate entries from PATH, keeping the first occurrence of each.

```sh
PATH=$(mpath trim)
```

**stdout:** cleaned PATH string
**stderr:** summary like `trimmed 3 non-existent, 1 duplicate`

### `mpath help`

Show usage with SGR-styled formatting. Also triggered by `mpath` with no arguments, `mpath -h`, or `mpath --help`.

## Options

| Flag | Effect |
|---|---|
| `-q`, `--quiet` | Suppress all informational stderr output. Errors still print. |

The flag can appear anywhere in the argument list:

```sh
PATH=$(mpath -q add .)
PATH=$(mpath add -q .)    # same thing
```

## Output channels

Understanding which file descriptor each command uses is key to scripting with `mpath`:

| Command | stdout (fd 1) | stderr (fd 2) | Exit code |
|---|---|---|---|
| `ls`, `help` | -- | listing / help text | 0 |
| `has` | -- | "yes" / "no" | 0 found, 1 not found |
| `add` | new PATH | status message | 0 success, 1 error |
| `remove` | new PATH | status message | 0 |
| `trim` | new PATH | summary | 0 |

Suppress status messages with `-q` or `2>/dev/null`:

```sh
PATH=$(mpath -q trim)           # quiet flag
PATH=$(mpath trim 2>/dev/null)  # redirect stderr
```

## Terminal behavior

- **Color:** SGR escape sequences are emitted only when the output fd is a tty. Piped or redirected output is always plain text. Escape sequences use targeted undo codes (`CSI 22m`, `CSI 39m`, etc.) rather than full resets, so `mpath` won't clobber surrounding terminal state.
- **Dimensions:** terminal size is detected via `ioctl(TIOCGWINSZ)`, falling back to `$COLUMNS`/`$LINES`, then 80x24.
- **Pager:** listings that exceed terminal height are piped through `$PAGER` (default: `less -R`).

## Shell integration examples

Add to your `.bashrc` / `.zshrc`:

```sh
# Ensure ~/bin and ~/.local/bin are in PATH
PATH=$(mpath -q add ~/bin)
PATH=$(mpath -q add ~/.local/bin)

# Clean up stale entries on shell start
PATH=$(mpath -q trim)
```

Handy aliases:

```sh
alias pa='PATH=$(mpath add .)'
alias pr='PATH=$(mpath remove .)'
alias pl='mpath ls -r'
```

## Requirements

- POSIX system (Linux, macOS, *BSD)
- C89 compiler (cc, gcc, clang)
- `make`

## License

Public domain.
