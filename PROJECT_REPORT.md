# csh — Custom Shell: Project Report

**Language:** C++17  
**Platform:** Linux (POSIX)  
**Build:** `g++ -std=c++17 -Wall -Wextra -Wshadow -Wno-unused-parameter -g`  
**Dependencies:** libreadline-dev

---

## 1. Project Overview

`csh` is a production-quality Unix shell implemented from scratch in C++17. It
demonstrates deep knowledge of OS internals: process creation, inter-process
communication via pipes, POSIX signal handling, terminal control (job control),
and RAII resource management. The codebase is structured in nine independent
modules, each with a single clear responsibility.

---

## 2. File Inventory

| File | Lines | Responsibility |
|------|------:|----------------|
| `src/lexer.h` + `lexer.cpp` | 44 + 215 | Tokeniser — handles quoting, escapes, all operators |
| `src/parser.h` + `parser.cpp` | 53 + 138 | Recursive-descent AST builder |
| `src/expand.h` + `expand.cpp` | 24 + 133 | `$VAR`, `~`, glob expansion |
| `src/job_control.h` + `job_control.cpp` | 74 + 325 | Job table, terminal handoff, fg/bg/wait |
| `src/signals.h` + `signals.cpp` | 23 + 55 | `sigaction` setup for parent and child |
| `src/builtins.h` + `builtins.cpp` | 49 + 252 | All 13 built-in commands |
| `src/executor.h` + `executor.cpp` | 67 + 340 | `FileDescriptor` RAII, fork/exec/pipe logic |
| `src/history.h` + `history.cpp` | 19 + 43 | `~/.csh_history` persistence |
| `src/main.cpp` | 78 | REPL loop, readline integration |
| `Makefile` | 42 | build / debug / test / valgrind targets |
| `tests/` (5 scripts) | ~200 | Phase-by-phase automated tests |
| `README.md` | ~180 | Architecture diagrams and explanations |

**Total source:** ~1,900 lines of C++17.

---

## 3. Architecture

```
Raw input string
       │
       ▼
  ┌──────────┐   tokenize()
  │  Lexer   │ ─────────────► vector<Token>
  └──────────┘
       │
       ▼
  ┌──────────┐   parse()
  │  Parser  │ ─────────────► CommandList  (vector<Statement>)
  └──────────┘                   │
                                 │  Statement: Pipeline + Connector (&&/||/;)
                                 │  Pipeline:  vector<Command> + background flag
                                 │  Command:   argv[] + redirect info
       │
       ▼
  ┌──────────┐   expandWords()
  │  Expand  │ ─────────────► variable / tilde / glob substitution
  └──────────┘
       │
       ▼
  ┌──────────┐
  │ Executor │
  └──────────┘
       │
       ├── Builtin?
       │     └── run in parent (fds saved/redirected/restored with RAII)
       │
       └── External?
             fork() × N  (one per command in the pipeline)
               │
               ├─ Child:  setpgid │ dup2 pipes │ close all pipes
               │          setupRedirectsInChild │ execvp
               │
               └─ Parent: setpgid │ close all pipes
                          waitForeground  OR  addJob (background)
```

---

## 4. Phase-by-Phase Feature Summary

### Phase 1 — Basic Execution
- `readline()` integration: line editing, arrow-key history navigation.
- **Lexer**: handles WORD, all redirection tokens, `|`, `&`, `&&`, `||`, `;`,
  quoted strings (`"…"` with `$VAR`/escape processing, `'…'` fully literal),
  escape sequences (`\n`, `\t`, `\\`), comments (`#`), and fd redirects (`2>`).
- **Parser**: builds `CommandList` (vector of `Statement` = `Pipeline` + connector).
- **Executor**: `fork()` + `execvp()` + `waitpid()` for external commands.  
  Every syscall return value is checked; errors reported via `strerror(errno)`.

### Phase 2 — Built-in Commands (run in parent process)
| Builtin | Notes |
|---------|-------|
| `cd`    | `chdir()`, updates `$PWD`/`$OLDPWD`; handles `~`, `-`, `~user` |
| `pwd`   | `getcwd()` |
| `exit`  | throws `ExitException` (caught in main); saves history first |
| `export VAR=val` | `setenv()`; bare `export` prints all env vars |
| `unset VAR` | `unsetenv()` |
| `echo [-n]` | space-joined args; `-n` suppresses newline |
| `help`  | lists all builtins |
| `jobs`  | prints job table |
| `fg / bg` | delegate to `JobControl`; accept `%id` or plain `id` |
| `history` | prints numbered history list |
| `true / false` | return 0 / 1 |

### Phase 3 — Redirection and Pipes
- `cmd < file` — `open(O_RDONLY)` + `dup2(fd, STDIN_FILENO)` in child.
- `cmd > file` — `open(O_WRONLY|O_CREAT|O_TRUNC)` + `dup2`.
- `cmd >> file` — same with `O_APPEND`.
- `cmd 2> file` — `dup2` onto `STDERR_FILENO`.
- `cmd 2>&1` — `dup2(STDOUT_FILENO, STDERR_FILENO)` **after** stdout redirect.
- `cmd1 | cmd2 | cmd3` — n-1 pipes, all fds properly closed in each child and
  in the parent (see Section 6).

### Phase 4 — Job Control
- `cmd &` — child process group created, job added to table, shell returns immediately.
- `jobs` — lists id, status (Running/Stopped), pgid, command string.
- `fg [%id]` — sends `SIGCONT`, transfers terminal with `tcsetpgrp`, waits.
- `bg [%id]` — sends `SIGCONT` without waiting, job stays in table as Running.
- **Ctrl+C** — SIGINT is ignored by shell; children (foreground pgroup) receive it.
- **Ctrl+Z** — SIGTSTP similarly delivered only to foreground pgroup; shell
  detects `WIFSTOPPED` in `waitForPgid`, inserts job into table as Stopped.
- `SIGCHLD` handler: sets `g_sigchld_received = 1` only (async-safe);  
  main loop calls `updateJobs()` before each prompt to reap zombies.

### Phase 5 — Quality of Life
- **Variable expansion**: `$VAR`, `${VAR}`, `$?`, `$$`, `$!`.
- **Tilde expansion**: `~` → `$HOME`; `~user` via `getpwnam()`.
- **Glob expansion**: `*.c`, `file?.txt`, `src/[abc]*` via `glob(3)` with
  `GLOB_NOCHECK` (unmatched patterns kept as-is).
- **`&&` / `||`**: evaluated with a `prev_connector` state variable (see
  Section 7 — Bug Fixes).
- **History**: up/down arrows via readline; persisted to `~/.csh_history` on exit;
  loaded on startup; ignores consecutive duplicates.

---

## 5. Key Design Decisions

### 5.1 RAII File Descriptor Wrapper

```cpp
class FileDescriptor {
    int fd_;
public:
    explicit FileDescriptor(int fd = -1) noexcept;
    ~FileDescriptor() noexcept { if (fd_ >= 0) close(fd_); }
    int  get()     const noexcept { return fd_; }
    int  release() noexcept;        // transfer ownership
    void reset()   noexcept;        // close now
    // non-copyable, move-only
};
```

Used wherever a file descriptor may be opened and then an early return or
exception could skip the matching `close()`.

### 5.2 ExitException for clean shutdown

`exit` throws `ExitException(code)` instead of calling `std::exit()`.  
This ensures `history.save()` runs (via the destructor / catch in `main`),
all stack-allocated objects are destroyed, and no atexit handlers of the parent
process run inside a forked child.

### 5.3 Process group setup (race avoidance)

```
Parent:  setpgid(child_pid, pgid);   // immediately after fork()
Child:   setpgid(0, pgid_or_self);   // immediately after fork()
```

Both calls are made regardless of which wins. The loser gets `EPERM`, which is
silently ignored. This eliminates the window where a Ctrl+C sent before
`setpgid` completes could reach the shell instead of the child.

### 5.4 Signal design

| Signal | Parent (shell) | Child (after fork, before exec) |
|--------|---------------|----------------------------------|
| SIGINT | SIG_IGN | SIG_DFL (Ctrl+C kills process) |
| SIGTSTP | SIG_IGN | SIG_DFL (Ctrl+Z stops process) |
| SIGQUIT | SIG_IGN | SIG_DFL |
| SIGTTOU | SIG_IGN | SIG_DFL |
| SIGTTIN | SIG_IGN | SIG_DFL |
| SIGCHLD | flag handler (SA_RESTART) | SIG_DFL |
| SIGPIPE | inherited (SIG_IGN) | SIG_DFL |

`SA_RESTART` on SIGCHLD prevents `waitpid` in the foreground path from
returning `EINTR` when a background job finishes while we're waiting for a
foreground one.

### 5.5 Pipe EOF guarantee

```
cmd0 --[w0]--> PIPE0 --[r0]--> cmd1 --[w1]--> PIPE1 --[r1]--> cmd2
```

After all `fork()`s, the parent closes every `[r_i]` and `[w_i]`. Each child
closes all pipe fds immediately after `dup2`-ing the two it needs. If even one
write-end is left open — in the parent or in a sibling — the reader never gets
EOF and hangs indefinitely. This is the single most common pipe bug.

### 5.6 &&/|| evaluation

The `connector` field in a `Statement` describes what connects that statement
to the **next** one — not whether to run the current one. The correct gate is
the **previous** statement's connector:

```cpp
auto prev = Statement::Connector::NONE;
for (const auto& stmt : list) {
    bool should_run = true;
    if (prev == AND && last != 0) should_run = false;  // previous failed
    if (prev == OR  && last == 0) should_run = false;  // previous succeeded
    if (should_run) last = executePipeline(stmt.pipeline);
    prev = stmt.connector;
}
```

---

## 6. Bugs Found and Fixed During Review

| # | Severity | Location | Description | Fix |
|---|----------|----------|-------------|-----|
| 1 | **Critical** | `lexer.cpp` | `(` or `)` caused an **infinite loop**: `readWord()` returned an empty token without advancing `pos_`, and the `default:` case also did not advance. | Added explicit `case '(':` / `case ')':` with `advance()`, plus a safety `advance()` in `default:` when the word is empty. |
| 2 | **Medium** | `executor.cpp` | Pipe creation failure loop called `close()` on **uninitialised fd values** (default-zero-init = `STDIN_FILENO`) for pipes that were never opened. | Introduced `pipes_created` counter; on failure, only close indices `[0, pipes_created)`. |
| 3 | **Medium** | `executor.cpp` | `executeBuiltinWithRedirects` **leaked saved fds** if `builtins_.execute()` threw `ExitException` (e.g., `exit > /dev/null`), because `restoreRedirects` was bypassed. | Wrapped the execute call in `try/catch(...)`, restoring fds before re-throwing. |
| 4 | **Minor** | `executor.cpp` | After `execvp` failure, `errno` was read **after** `fprintf`, which can overwrite it. `_exit` used a potentially stale `errno`. | Saved `errno` into `exec_errno` immediately after `execvp` returns; used `exec_errno` in both `strerror` and `_exit`. |

---

## 7. Data Structures

```cpp
struct Token      { enum class Type { WORD, PIPE, REDIRECT_*, AND, OR, … }; string value; };
struct Command    { vector<string> argv; string stdin_file, stdout_file, stderr_file;
                    bool append_stdout, stderr_to_stdout; };
struct Pipeline   { vector<Command> commands; bool background; };
struct Statement  { Pipeline pipeline; enum class Connector { NONE, AND, OR }; };
using CommandList = vector<Statement>;

struct Job        { int id; pid_t pgid; string command_str;
                    enum class Status { RUNNING, STOPPED, DONE }; vector<pid_t> pids; };
struct ShellState { int last_exit; pid_t shell_pid, last_bg_pid; };
```

---

## 8. Build Targets

```
make              # default: builds ./csh
make debug        # AddressSanitizer + UBSan (-fsanitize=address,undefined)
make test         # runs tests/run_tests.sh (5 phase scripts)
make valgrind     # valgrind --leak-check=full --track-fds=yes
make clean        # remove *.o *.d csh
```

---

## 9. Test Coverage

| Phase Script | What is tested |
|-------------|----------------|
| `test_phase1.sh` | External commands, quoted strings, escape sequences, non-existent command (exit 127), semicolon separator |
| `test_phase2.sh` | `cd`/`pwd`/`cd -`/`cd ~`, `export`, `unset`, `echo`, `exit` with code, `help` |
| `test_phase3.sh` | `<`, `>`, `>>`, two/three-stage pipes, `2>`, `2>&1`, pipe + redirect combo |
| `test_phase4.sh` | Background job doesn't block foreground, `jobs` lists job, `bg`/`fg` don't crash |
| `test_phase5.sh` | `$HOME`, `$?`, `$$`, `~` expansion, `&&`/`||` short-circuit, glob `*.txt`, `history` |

---

## 10. Known Limitations

| Feature | Status |
|---------|--------|
| Command substitution `$(…)` / `` `…` `` | Not implemented |
| Arithmetic expansion `$((…))` | Not implemented |
| Here-documents `<<EOF` | Not implemented |
| Shell functions / `if` / `for` / `while` | Not implemented |
| Subshell grouping `( … )` / `{ … }` | Not implemented |
| Arbitrary fd redirects (`3>&1`, `4<file`) | Only `2>`, `2>>`, `2>&1` are handled |
| `!` history expansion | Not implemented |
| `set -e` / `set -o` shell options | Not implemented |
| Job notification during command execution | Only shown before next prompt |

---

## 11. How to Build and Run

```bash
# On Ubuntu/Debian:
sudo apt install build-essential libreadline-dev

# On Fedora/RHEL:
sudo dnf install gcc-c++ readline-devel

# Build
cd csh
make

# Run
./csh

# Run tests
make test

# Debug build (AddressSanitizer + UBSan)
make debug && ./csh

# Memory/fd leak check
make valgrind
```

> **Windows users:** Run inside WSL (Windows Subsystem for Linux).  
> **macOS users:** `brew install readline` and set `LDFLAGS=-L$(brew --prefix readline)/lib CPPFLAGS=-I$(brew --prefix readline)/include`.

---

## 12. Sample Session

```
csh:~$ echo "Hello, World!"
Hello, World!
csh:~$ export GREETING=hi && echo $GREETING
hi
csh:~$ ls *.md | grep README | wc -l
1
csh:~$ sleep 5 &
[1] 12345
csh:~$ jobs
[1]  Running   12345   sleep 5 &
csh:~$ fg %1
sleep 5
^Z
[1]+  Stopped                 sleep 5
csh:~$ bg %1
[1] sleep 5 &
csh:~$ false || echo "fallback"
fallback
csh:~$ exit
```
