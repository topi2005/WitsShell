# witsshell

A Unix-like command-line interpreter written in C, built as part of the Operating Systems and System Programming course at the University of the Witwatersrand.

## Overview

`witsshell` is a lightweight shell that runs in a loop, parsing and executing commands via Linux system calls. It supports interactive and batch execution modes, built-in commands, output redirection, and parallel command execution — all implemented without using `system()`.

---

## Features

- **Interactive & batch modes** — prompts the user in interactive mode; reads commands from a file in batch mode
- **External command execution** — resolves executables via a configurable path list using `access()`, then runs them with `fork()` + `execv()`
- **Built-in commands** — `exit`, `cd`, `path`
- **Output redirection** — routes stdout and stderr to a file using `open()` and `dup2()`
- **Parallel execution** — runs multiple commands concurrently using `&`, collecting all child PIDs before waiting
- **Robust error handling** — uniform error message written to `STDERR_FILENO`; continues loop after most errors

---

## Build

```bash
gcc -o witsshell witsshell.c
```

---

## Usage

```bash
# Interactive mode
./witsshell

# Batch mode
./witsshell <batchfile>
```

Any other number of arguments prints an error and exits with code 1.

---

## Built-in Commands

| Command | Description |
|---|---|
| `exit` | Terminates the shell with `exit(0)` |
| `cd <dir>` | Changes the current directory via `chdir()`; requires exactly one argument |
| `path [dir1 dir2 ...]` | Replaces the search path list; empty list disables external commands |

---

## Output Redirection

Route stdout and stderr of a command to a file:

```bash
witsshell> ls -la /tmp > output.txt
```

Implemented in the child process after `fork()` and before `execv()` using `open()` with `O_CREAT|O_TRUNC|O_WRONLY` and `dup2()` to remap both `STDOUT_FILENO` and `STDERR_FILENO`.

---

## Parallel Execution

Run multiple commands concurrently by separating them with `&`:

```bash
witsshell> sleep 2 & echo hello & ls
```

Each command is launched in its own child process. The parent collects all PIDs and calls `waitpid()` on each before reading the next line.

---

## Path Resolution

The shell maintains a list of directories to search when resolving a command name. The default path is `/bin/` only.

For each directory in the list, the shell builds `<dir>/<command>` and calls `access(..., X_OK)`. The first match is passed to `execv()`. If no match is found, an error is printed.

The `path` built-in replaces the list entirely:

```bash
witsshell> path /bin /usr/bin
```

---

## Error Handling

All shell-level errors produce the same message written directly to `STDERR_FILENO`:

```
An error has occurred
```

The shell continues after most errors. Invalid invocation or an unreadable batch file causes immediate exit with code 1.

---

## Testing

Tests run in batch mode using `test-witsshell.sh`. Each numbered test includes:

| File | Purpose |
|---|---|
| `<n>.desc` | Human-readable description |
| `<n>.in` | Commands fed to the shell in batch mode |
| `<n>.out` | Expected stdout |
| `<n>.err` | Expected stderr |
| `<n>.rc` | Expected return code |
| `<n>.run` | Exact command used to run the test |

```bash
bash test-witsshell.sh
```

Output is written to `test-out/` for comparison against expected files.

---

## Implementation Notes

- Input is read with `getline()`; lines are parsed with `strsep()`
- Parallel commands are split on `&` before tokenisation
- Redirection (`>`) is detected after splitting and before `execv()`
- `system()` is never used — all process control goes through `fork()`, `execv()`, and `waitpid()`
- All system call return values are validated

---

## Key System Calls Used

`fork()` · `execv()` · `waitpid()` · `chdir()` · `access()` · `open()` · `dup2()` · `getline()` · `write()`
