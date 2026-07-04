# 🐚 SeaShell (csh)

> A production-quality Unix shell written from scratch in **C++17** — demonstrating deep knowledge of OS internals: process creation, pipe mechanics, signal handling, terminal control, and job control.

[![Language](https://img.shields.io/badge/language-C%2B%2B17-blue.svg)](https://en.cppreference.com/w/cpp/17)
[![Platform](https://img.shields.io/badge/platform-Linux%20%7C%20macOS-lightgrey.svg)](https://github.com/himanshu37377)
[![License](https://img.shields.io/badge/license-MIT-green.svg)](LICENSE)

---

## 📖 Overview

**SeaShell** (`csh`) is a fully functional interactive Unix shell built entirely from scratch. It supports pipes, redirections, background job control, variable expansion, glob patterns, signal handling, and readline-based line editing — just like `bash` or `zsh`.

It is structured into **9 independent modules**, each with a single clear responsibility, totalling ~1,900 lines of clean, well-documented C++17.

---

## ✨ Features

### Core
- 🔤 **Readline integration** — line editing, arrow-key history navigation
- ⚙️ **External command execution** — `fork()` + `execvp()` + `waitpid()`
- 🔗 **Pipes** — multi-stage pipelines (`cmd1 | cmd2 | cmd3`)
- 📂 **Redirections** — `<`, `>`, `>>`, `2>`, `2>>`, `2>&1`
- 🔀 **Logical operators** — `&&`, `||`, `;`
- 🏃 **Background jobs** — `cmd &`, `jobs`, `fg`, `bg`
- 📡 **Signal handling** — `SIGINT`, `SIGTSTP`, `SIGCHLD`, `SIGTTOU`, `SIGTTIN`
- 💼 **Job control** — process groups, terminal ownership via `tcsetpgrp`

### Expansion
- `$VAR`, `${VAR}` — environment variable expansion
- `$?`, `$$`, `$!` — special shell variables
- `~`, `~/path`, `~user` — tilde expansion
- `*.c`, `file?.txt`, `[abc]*` — glob expansion via `glob(3)`
- `"double quoted"` — `$VAR` expansion inside quotes
- `'single quoted'` — fully literal, no expansion

### Built-in Commands

| Command | Description |
|---------|-------------|
| `cd [dir]` | Change directory; supports `~`, `-`, `~user` |
| `pwd` | Print working directory |
| `exit [code]` | Exit shell; saves history first |
| `export VAR=val` | Set and export environment variable |
| `unset VAR` | Remove environment variable |
| `echo [-n] args` | Print arguments |
| `jobs` | List background/stopped jobs |
| `fg [%id]` | Bring job to foreground |
| `bg [%id]` | Resume stopped job in background |
| `history` | Show command history |
| `help` | List all built-ins |
| `true` / `false` | Return exit code 0 / 1 |

---

## 🏗️ Architecture

```
Raw input string
       │
       ▼
  ┌─────────┐
  │  Lexer  │  tokenize()  →  vector<Token>
  └─────────┘
       │  Tokens: WORD | PIPE | REDIRECT_* | AND | OR | SEMICOLON | BACKGROUND
       ▼
  ┌─────────┐
  │ Parser  │  parse()     →  CommandList (vector<Statement>)
  └─────────┘
       │  Statement: Pipeline + Connector (&&/||/;)
       │  Pipeline:  vector<Command> + background flag
       │  Command:   argv[] + redirect info
       ▼
  ┌──────────┐
  │  Expand  │  expandWords() → variable/tilde/glob substitution
  └──────────┘
       │
       ▼
  ┌──────────┐
  │ Executor │  executePipeline()
  └──────────┘
       │
       ├── Builtin? → run in parent process (with saved/restored fds)
       │
       └── External?
             fork() × N  (one per command in pipeline)
             │
             ├─ Child:  setpgid │ dup2 pipes │ setupRedirects │ execvp
             └─ Parent: setpgid │ close all pipes │ waitForeground / addJob
```

### Module Responsibilities

| File | Lines | Responsibility |
|------|------:|----------------|
| `src/lexer.h/.cpp` | 259 | Tokeniser — handles quoting, escapes, all operators |
| `src/parser.h/.cpp` | 191 | Recursive-descent AST builder |
| `src/expand.h/.cpp` | 157 | `$VAR`, `~`, glob expansion |
| `src/executor.h/.cpp` | 409 | `FileDescriptor` RAII, fork/exec/pipe logic |
| `src/builtins.h/.cpp` | 301 | All 13 built-in commands |
| `src/job_control.h/.cpp` | 399 | Job table, terminal handoff, fg/bg/wait |
| `src/signals.h/.cpp` | 78 | `sigaction` setup for parent and child |
| `src/history.h/.cpp` | 62 | `~/.csh_history` persistence |
| `src/main.cpp` | 123 | REPL loop, readline integration |

---

## 🚀 Build & Run

### Prerequisites

**Linux (Debian/Ubuntu):**
```bash
sudo apt install build-essential libreadline-dev
```

**Linux (Fedora/RHEL):**
```bash
sudo dnf install gcc-c++ readline-devel
```

**macOS (Homebrew):**
```bash
brew install readline
```

### Build

```bash
git clone https://github.com/himanshu37377/seashell-csh.git
cd seashell-csh
make
```

**macOS build:**
```bash
g++ -std=c++17 -Wall -Wextra -Wshadow -Wno-unused-parameter -Wno-writable-strings -g \
  -I$(brew --prefix readline)/include \
  src/*.cpp \
  -L$(brew --prefix readline)/lib -lreadline \
  -o csh
```

### Run

```bash
./csh
```

### Other Targets

```bash
make debug    # AddressSanitizer + UBSan
make valgrind # Memory/fd leak check
make clean    # Remove build artifacts
```

---

## 🖥️ Sample Session

```
csh:~$ echo "Hello, SeaShell!"
Hello, SeaShell!

csh:~$ export GREETING=hi && echo $GREETING
hi

csh:~$ ls *.cpp | grep executor | wc -l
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

csh:~$ false || echo "fallback works"
fallback works

csh:~$ history
    1  echo "Hello, SeaShell!"
    2  export GREETING=hi && echo $GREETING
    3  ls *.cpp | grep executor | wc -l

csh:~$ exit
```

---

## 🔧 Supported Syntax

```sh
cmd arg1 arg2                    # basic execution
cmd1 ; cmd2                      # sequential
cmd1 && cmd2                     # AND (run cmd2 only if cmd1 succeeds)
cmd1 || cmd2                     # OR  (run cmd2 only if cmd1 fails)
cmd1 | cmd2 | cmd3               # pipeline
cmd < infile                     # stdin redirect
cmd > outfile                    # stdout redirect (truncate)
cmd >> outfile                   # stdout redirect (append)
cmd 2> errfile                   # stderr redirect
cmd 2>&1                         # merge stderr into stdout
cmd &                            # background execution
"hello $VAR"                     # double-quoted string (expansion inside)
'literal'                        # single-quoted string (no expansion)
$VAR  ${VAR}                     # environment variable expansion
$?  $$  $!                       # special variables
~  ~/path  ~user                 # tilde expansion
*.c  file?.txt  src/[abc]*.cpp   # glob expansion
# comment                        # rest of line ignored
```

---

## ⚠️ Known Limitations

- No command substitution (`$(...)` or `` `...` ``)
- No arithmetic expansion (`$((...))`)
- No here-documents (`<<EOF`)
- No shell functions or control flow (`if`, `for`, `while`)
- No `{}` or `()` grouping
- Only `2>&1` is recognised as "merge stderr to stdout"
- History is a simple line store; no `!` history expansion

---

## 🔑 Key Design Decisions

### RAII File Descriptor Wrapper
```cpp
class FileDescriptor {
    ~FileDescriptor() noexcept { if (fd_ >= 0) close(fd_); }
    // non-copyable, move-only
};
```
Guarantees no fd leaks even when exceptions are thrown.

### Race-Free Process Groups
Both parent and child call `setpgid(child_pid, pgid)` immediately after `fork()`. The loser gets harmless `EPERM`. Eliminates Ctrl+C race windows.

### Pipe EOF Guarantee
After all `fork()`s, the parent closes **every** pipe fd. Each child closes all unused pipe fds. One stray open write-end = reader hangs forever.

### ExitException for Clean Shutdown
`exit` throws `ExitException(code)` instead of `std::exit()` — ensures history is saved and all destructors run cleanly.

---

## 👤 Author

**himanshu37377** — [github.com/himanshu37377](https://github.com/himanshu37377)
**krish-2325** - [github.com/krish-2325](https://github.com/krish-2325)

---

## 📄 License

This project is licensed under the MIT License.
