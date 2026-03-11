# Mini UNIX Shell (C)

UNIX-style interactive shell written in C. It executes external programs (via `execvp(3)`),
supports basic built-ins, I/O redirection, a single pipeline, background execution, and
robust signal handling so the shell stays responsive.

## Features

- External commands: PATH lookup via `execvp()`
- Argument parsing: whitespace normalization + quoted-string handling
- I/O redirection: `<` and `>` using `dup2()`
- Single pipeline: `cmd1 | cmd2` using `pipe()` + `dup2()`
- Background execution: `&` (foreground waits via `waitpid()`)
- Built-ins: `cd`, `exit`
- Signal handling:
  - `SIGCHLD` cleanup to avoid zombie processes
  - `SIGINT` handling so `Ctrl+C` does not terminate the shell
- Usability:
  - Prompt history scrolling via up/down arrows (terminal in non-canonical mode via `termios`)
  - Colored prompt with current directory and time

## Architecture Notes (High Level)

1. **Read-eval loop**: read a line, parse it, dispatch built-ins or fork/exec.
2. **Parser**: tokenizes input while preserving quoted strings and trimming extra spaces.
3. **Execution**:
   - **External command**: `fork()` then `execvp()`; parent optionally `waitpid()`
   - **Redirection**: open target file and `dup2()` to `STDIN_FILENO` / `STDOUT_FILENO`
   - **Pipeline**: create a pipe, fork left/right children, connect ends with `dup2()`
   - **Background jobs**: if `&` present, do not block the prompt; rely on `SIGCHLD` cleanup
4. **Signals**: `sigaction()` used instead of `signal()` for more reliable behavior.

## Prerequisites

- Linux environment
- GCC:
  - `gcc >= 4.7` (with `-std=c11`) or
  - `gcc >= 4.9`

## Build and Run

```bash
make
./mini-shell
```

## Usage Examples

```sh
ls
echo "hello      world"
cat < file.txt
ping google.com &
ls -l | grep "mini"
cd ..
exit
```

## Test Suite

```bash
./mini-shell < test.sh
```

## Project Layout

- `mini-shell.c`: shell implementation
- `Makefile`: build rules
- `test.sh`: basic test suite / smoke checks
- `demo_screenshots/`: example runs and expected behavior screenshots
