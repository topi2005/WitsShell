#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <errno.h>

// Constants & Utilities

static const char ERROR_MSG[] = "An error has occurred\n";

static void print_error(void) {
    write(STDERR_FILENO, ERROR_MSG, strlen(ERROR_MSG));
}

// Trim trailing whitespace 
static char *trim(char *s) {
    if (!s) return s;
    while (*s && (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r')) s++;
    if (*s == '\0') return s;
    char *end = s + strlen(s) - 1;
    while (end > s && (*end == ' ' || *end == '\t' || *end == '\n' || *end == '\r')) {
        *end = '\0';
        end--;
    }
    return s;
}

// Split a line by a delimiter char into an array of strings (NULL-terminated).
static char **split_by_char(const char *line, char delim, int keep_empty) {
    if (!line) return NULL;
    size_t cap = 8, n = 0;
    char **out = malloc(sizeof(char*) * cap);
    if (!out) { print_error(); exit(1); }

    const char *start = line;
    const char *p = line;
    while (1) {
        if (*p == delim || *p == '\0') {
            size_t len = p - start;
            if (keep_empty || len > 0) {
                char *piece = malloc(len + 1);
                if (!piece) { print_error(); exit(1); }
                memcpy(piece, start, len);
                piece[len] = '\0';
                if (n + 1 >= cap) { cap *= 2; out = realloc(out, sizeof(char*) * cap); if (!out) { print_error(); exit(1); } }
                out[n++] = piece;
            }
            if (*p == '\0') break;
            start = p + 1;
        }
        p++;
    }
    out = realloc(out, sizeof(char*) * (n + 1));
    if (!out) { print_error(); exit(1); }
    out[n] = NULL;
    return out;
}

static void free_str_array(char **arr) {
    if (!arr) return;
    for (size_t i = 0; arr[i]; i++) free(arr[i]);
    free(arr);
}

// Tokenize by whitespace using strsep() semantics; removes empty tokens.
static char **tokenize_whitespace(char *line) {
    size_t cap = 8, n = 0;
    char **argv = malloc(sizeof(char*) * cap);
    if (!argv) { print_error(); exit(1); }

    const char *delim = " \t\n\r";
    char *s = line;
    char *tok;
    while ((tok = strsep(&s, delim)) != NULL) {
        if (*tok == '\0') continue;
        if (n + 1 >= cap) { cap *= 2; argv = realloc(argv, sizeof(char*) * cap); if (!argv) { print_error(); exit(1); } }
        argv[n++] = tok;
    }
    argv[n] = NULL;
    return argv;
}


typedef struct {
    char **dirs; // NULL-terminated
} PathList;

static void path_init(PathList *pl) {
    pl->dirs = malloc(sizeof(char*) * 2);
    if (!pl->dirs) { print_error(); exit(1); }
    pl->dirs[0] = strdup("/bin");
    pl->dirs[1] = NULL;
}

static void path_free(PathList *pl) {
    if (!pl || !pl->dirs) return;
    for (size_t i = 0; pl->dirs[i]; i++) free(pl->dirs[i]);
    free(pl->dirs);
    pl->dirs = NULL;
}

static void path_set(PathList *pl, char **newdirs) {
    path_free(pl);
    size_t n = 0; if (newdirs) { while (newdirs[n]) n++; }
    pl->dirs = malloc(sizeof(char*) * (n + 1));
    if (!pl->dirs) { print_error(); exit(1); }
    for (size_t i = 0; i < n; i++) {
        pl->dirs[i] = strdup(newdirs[i]);
        if (!pl->dirs[i]) { print_error(); exit(1); }
    }
    pl->dirs[n] = NULL;
}

static char *resolve_executable(PathList *pl, const char *cmd) {
    if (!cmd || !*cmd) return NULL;
    if (strchr(cmd, '/')) {
        if (access(cmd, X_OK) == 0) return strdup(cmd);
        return NULL;
    }
    if (!pl->dirs || !pl->dirs[0]) return NULL;
    for (size_t i = 0; pl->dirs[i]; i++) {
        const char *dir = pl->dirs[i];
        size_t need = strlen(dir) + 1 + strlen(cmd) + 1;
        char *candidate = malloc(need);
        if (!candidate) { print_error(); exit(1); }
        snprintf(candidate, need, "%s/%s", dir, cmd);
        if (access(candidate, X_OK) == 0) return candidate;
        free(candidate);
    }
    return NULL;
}

typedef struct {
    char **argv;        // NULL-terminated tokens; argv[0] is command
    char *redirect_out; // filename or NULL
} ParsedCommand;

static int parse_redirection(char *cmd_str, ParsedCommand *pc) {
   
    pc->argv = NULL;
    pc->redirect_out = NULL;

    char *gt = strchr(cmd_str, '>');
    if (gt) {
        // Ensure only one '>'
        char *gt2 = strchr(gt + 1, '>');
        if (gt2) return -1; // syntax error

        // split: left is cmd_str .. (gt-1), right is gt+1 ..
        *gt = '\0';
        char *left = trim(cmd_str);
        if (*left == '\0') return -1; // no command before '>'

        char *right = trim(gt + 1);
        if (*right == '\0') return -1; // need a filename

        // Tokenize right by whitespace -> must be exactly one token
        char *right_copy = strdup(right);
        if (!right_copy) { print_error(); exit(1); }
        char **rtoks = tokenize_whitespace(right_copy);
        int count = 0; while (rtoks[count]) count++;
        if (count != 1) { free(right_copy); free(rtoks); return -1; }

        pc->redirect_out = strdup(rtoks[0]);
        free(rtoks);
        free(right_copy);

        // Tokenize left into argv (tokens point into cmd_str)
        pc->argv = tokenize_whitespace(left);
        if (!pc->argv || !pc->argv[0]) {
            if (pc->redirect_out) { free(pc->redirect_out); pc->redirect_out = NULL; }
            return -1;
        }
    } else {
        // No redirection; whole string is the command
        char *left = trim(cmd_str);
        if (*left == '\0') return -1; // empty command
        pc->argv = tokenize_whitespace(left);
        if (!pc->argv || !pc->argv[0]) return -1;
        pc->redirect_out = NULL;
    }
    return 0;
}

static void free_parsed_command(ParsedCommand *pc) {
    if (!pc) return;
    free(pc->argv); // pointers inside argv point to the original buffer; free the array only
    if (pc->redirect_out) free(pc->redirect_out);
}

static int is_builtin(const char *cmd) {
    return (strcmp(cmd, "exit") == 0) || (strcmp(cmd, "cd") == 0) || (strcmp(cmd, "path") == 0);
}

static int run_builtin(ParsedCommand *pc, PathList *paths, int *should_exit) {
    char **argv = pc->argv;
    if (strcmp(argv[0], "exit") == 0) {
        if (argv[1] != NULL) { print_error(); return 0; }
        *should_exit = 1;
        return 0;
    } else if (strcmp(argv[0], "cd") == 0) {
        if (!argv[1] || argv[2]) { print_error(); return 0; }
        if (chdir(argv[1]) != 0) { print_error(); }
        return 0;
    } else if (strcmp(argv[0], "path") == 0) {
        size_t n = 0; while (argv[1 + n]) n++;
        char **dirs = NULL;
        if (n > 0) {
            dirs = malloc(sizeof(char*) * (n + 1)); if (!dirs) { print_error(); exit(1); }
            for (size_t i = 0; i < n; i++) dirs[i] = argv[1 + i];
            dirs[n] = NULL;
        }
        path_set(paths, dirs);
        if (dirs) free(dirs);
        return 0;
    }
    return -1;
}

static pid_t launch_external(ParsedCommand *pc, PathList *paths) {
    char *resolved = resolve_executable(paths, pc->argv[0]);
    if (!resolved) { print_error(); return -1; }

    pid_t pid = fork();
    if (pid < 0) {
        print_error();
        free(resolved);
        return -1;
    }
    if (pid == 0) {
        if (pc->redirect_out) {
            int fd = open(pc->redirect_out, O_CREAT | O_TRUNC | O_WRONLY, 0666);
            if (fd < 0) { print_error(); _exit(1); }
            if (dup2(fd, STDOUT_FILENO) < 0 || dup2(fd, STDERR_FILENO) < 0) {
                print_error(); close(fd); _exit(1);
            }
            close(fd);
        }
        execv(resolved, pc->argv);
        print_error();
        _exit(1);
    }

    free(resolved);
    return pid;
}

// Execute a single command string (possibly with redirection). Returns: >=0 pid for external, 0 for builtin, -1 on parse error/failure
static pid_t execute_one(char *cmd_str, PathList *paths, int *should_exit) {
    ParsedCommand pc = {0};
    if (parse_redirection(cmd_str, &pc) != 0) {
        print_error();
        // parse_redirection guarantees it didn't leave allocated redirect_out behind on error
        return -1;
    }

    pid_t result = 0;
    if (is_builtin(pc.argv[0])) {
        // Spec doesn't require redirection for builtins; treat as error if provided.
        if (pc.redirect_out) { print_error(); free_parsed_command(&pc); return -1; }
        run_builtin(&pc, paths, should_exit);
        result = 0; // no child
    } else {
        result = launch_external(&pc, paths);
    }

    free_parsed_command(&pc);
    return result;
}

// Process a full input line: may contain parallel commands separated by '&'
static int process_line(char *line_buf, PathList *paths, int *should_exit) {
    char *trimmed = trim(line_buf);
    if (*trimmed == '\0') return 0; // ignore empty

    // Split by '&' to support parallel commands
    char **parts = split_by_char(trimmed, '&', 0 /*drop empties*/);
    if (!parts) return 0;

    // Launch all external commands first, collect pids
    size_t pid_cap = 8, pid_n = 0;
    pid_t *pids = malloc(sizeof(pid_t) * pid_cap);
    if (!pids) { print_error(); free_str_array(parts); return -1; }

    for (size_t i = 0; parts[i]; i++) {
        char *segment = trim(parts[i]);
        if (*segment == '\0') continue;

        // execute_one may fork or run builtin
        pid_t pid = execute_one(segment, paths, should_exit);
        if (*should_exit) { // exit built-in terminates immediately (ignore rest of the line)
            free_str_array(parts);
            free(pids);
            return 1; // signal caller to exit
        }
        if (pid > 0) {
            if (pid_n >= pid_cap) { pid_cap *= 2; pids = realloc(pids, sizeof(pid_t) * pid_cap); if (!pids) { print_error(); free_str_array(parts); return -1; } }
            pids[pid_n++] = pid;
        }
    }

    // Wait for all children
    for (size_t i = 0; i < pid_n; i++) {
        int status;
        while (waitpid(pids[i], &status, 0) < 0 && errno == EINTR) {
            // retry
        }
    }

    free(pids);
    free_str_array(parts);
    return 0;
}

// -----------------------------
// Main
// -----------------------------
int main(int argc, char *argv[]) {
    FILE *input = NULL;
    int interactive = 0;

    if (argc == 1) {
        interactive = 1;
        input = stdin;
    } else if (argc == 2) {
        interactive = 0;
        input = fopen(argv[1], "r");
        if (!input) {
            print_error();
            exit(1);
        }
    } else {
        print_error();
        exit(1);
    }

    PathList paths; path_init(&paths);

    char *line = NULL; size_t len = 0; ssize_t nread;
    int should_exit = 0;

    if (interactive) {
        while (1) {
            fprintf(stdout, "witsshell> ");
            fflush(stdout);
            nread = getline(&line, &len, input);
            if (nread == -1) break; // EOF -> exit(0)
            if (process_line(line, &paths, &should_exit) == 1 || should_exit) {
                break;
            }
        }
    } else {
        while ((nread = getline(&line, &len, input)) != -1) {
            if (process_line(line, &paths, &should_exit) == 1 || should_exit) {
                break;
            }
        }
    }

    free(line);
    if (input && input != stdin) fclose(input);
    path_free(&paths);

    // On EOF in either mode or an explicit exit -> exit(0)
    return 0;
}
