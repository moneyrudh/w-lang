#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <spawn.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/wait.h>
#include <fcntl.h>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#include <stdint.h>
#include <limits.h>

#include "driver.h"

// everything the toolchain runs starts with wlang's environment
extern char** environ;

#define DEFAULT_CC "cc"

// ==================== the standard library ====================

// wlang's own path (the file itself, links followed), or NULL
static char* executable_path(void) {
#ifdef __APPLE__
    uint32_t size = 0;
    _NSGetExecutablePath(NULL, &size);
    char* path = malloc(size + 1);
    if (!path || _NSGetExecutablePath(path, &size) != 0) {
        free(path);
        return NULL;
    }
    char* resolved = realpath(path, NULL);
    free(path);
    return resolved;
#else
    return realpath("/proc/self/exe", NULL);
#endif
}

static bool is_directory(const char* path) {
    DIR* dir = opendir(path);
    if (dir) closedir(dir);
    return dir != NULL;
}

char* standard_library_dir(void) {
    const char* override = getenv("WLANG_STDLIB");
    if (override && *override) return strdup(override);

    char* exe = executable_path();
    if (!exe) return NULL;
    char* slash = strrchr(exe, '/');
    if (slash) *slash = '\0';   // the folder wlang is in
    // installed: <prefix>/bin/wlang and <prefix>/share/wlang/lib; built here: build/wlang and stdlib/
    const char* candidates[] = { "/../share/wlang/lib", "/../stdlib" };
    char* found = NULL;
    for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]) && !found; i++) {
        size_t size = strlen(exe) + strlen(candidates[i]) + 1;
        char* dir = malloc(size);
        if (!dir) {
            fprintf(stderr, "Out of memory\n");
            exit(1);
        }
        snprintf(dir, size, "%s%s", exe, candidates[i]);
        if (is_directory(dir)) {
            found = realpath(dir, NULL);
        }
        free(dir);
    }
    free(exe);
    return found;
}

const char* default_c_compiler(void) {
    const char* cc = getenv("CC");
    return (cc && *cc) ? cc : DEFAULT_CC;
}

char* path_join(const char* dir, const char* name) {
    size_t size = strlen(dir) + 1 + strlen(name) + 1;
    char* path = malloc(size);
    snprintf(path, size, "%s/%s", dir, name);
    return path;
}

// starts argv[0] (searched in PATH when search_path) and waits for it.
// returns its exit code, 128 + N if signal N killed it, or -1 if it couldn't start (errno set)
static int spawn_and_wait(char* const argv[], bool search_path) {
    // the child shares the terminal: anything buffered here must come out first
    fflush(stdout);
    fflush(stderr);

    pid_t pid;
    int error = search_path ? posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ)
                            : posix_spawn(&pid, argv[0], NULL, NULL, argv, environ);
    if (error != 0) {
        errno = error;
        return -1;
    }

    // Ctrl-C reaches the child too; wlang outlives it so it can clean up and pass on the status
    void (*old_int)(int) = signal(SIGINT, SIG_IGN);
    void (*old_quit)(int) = signal(SIGQUIT, SIG_IGN);

    int status;
    pid_t waited;
    do {
        waited = waitpid(pid, &status, 0);
    } while (waited == -1 && errno == EINTR);

    signal(SIGINT, old_int);
    signal(SIGQUIT, old_quit);

    if (waited == -1) {
        return -1;
    }
    if (WIFSIGNALED(status)) {
        return 128 + WTERMSIG(status);
    }
    return WEXITSTATUS(status);
}

// ==================== libraries ====================

// a growing argv
typedef struct {
    char** items;
    int count, capacity;
} Args;

static void add_arg(Args* args, const char* arg) {
    if (args->count + 1 >= args->capacity) {
        args->capacity = args->capacity ? args->capacity * 2 : 16;
        args->items = realloc(args->items, sizeof(char*) * (size_t)args->capacity);
        if (!args->items) {
            fprintf(stderr, "Out of memory\n");
            exit(1);
        }
    }
    args->items[args->count] = strdup(arg);
    if (!args->items[args->count]) {
        fprintf(stderr, "Out of memory\n");
        exit(1);
    }
    args->count++;
    args->items[args->count] = NULL;
}

static void free_args(Args* args) {
    for (int i = 0; i < args->count; i++) free(args->items[i]);
    free(args->items);
}

// `pkg-config --cflags --libs name`, its words added to args. false (nothing added) when
// pkg-config isn't there or doesn't know the library. No shell runs: the name goes as one argument
static bool add_pkg_config_flags(Args* args, const char* name) {
    int fds[2];
    if (pipe(fds) != 0) return false;
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO);
    posix_spawn_file_actions_addclose(&actions, fds[0]);
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    char* argv[] = { "pkg-config", "--cflags", "--libs", (char*)name, NULL };
    pid_t pid;
    int spawned = posix_spawnp(&pid, argv[0], &actions, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    close(fds[1]);
    if (spawned != 0) {
        close(fds[0]);
        return false;
    }

    char* output = NULL;
    size_t length = 0;
    char chunk[512];
    ssize_t got;
    while ((got = read(fds[0], chunk, sizeof(chunk))) > 0) {
        char* grown = realloc(output, length + (size_t)got + 1);
        if (!grown) {
            fprintf(stderr, "Out of memory\n");
            exit(1);
        }
        output = grown;
        memcpy(output + length, chunk, (size_t)got);
        length += (size_t)got;
        output[length] = '\0';
    }
    close(fds[0]);
    int status;
    bool ok = waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0 && output;
    if (ok) {
        for (char* word = strtok(output, " \t\n"); word; word = strtok(NULL, " \t\n")) add_arg(args, word);
    }
    free(output);
    return ok;
}

bool compile_c(const char* cc, const char* c_path, const char* exe_path, const Libraries* libraries) {
    // -O2: W programs (games especially) run much faster. The generated C is written so the
    // optimizer can't change what the program does: num arithmetic is defined (D11) and every
    // loop is `while (true)` with its condition inside (codegen/control_flow.c)
    Args args = { 0 };
    const char* start[] = { cc, "-O2", c_path, "-o", exe_path };
    for (size_t i = 0; i < sizeof(start) / sizeof(start[0]); i++) add_arg(&args, start[i]);
    // an ext fun declared other than C has it (sqrt with real, which is C's float, where C's
    // takes a double) is only a warning in C, and the program would run with wrong values.
    // The generated C itself has no warnings, so with ext funs every warning is an error
    bool has_ext = libraries && libraries->has_ext_functions;
    if (has_ext) add_arg(&args, "-Werror");
    // standard modules' C helpers (stdlib/raylib.c), compiled with the program
    for (int i = 0; libraries && i < libraries->c_source_count; i++) add_arg(&args, libraries->c_sources[i]);
    // ext lib: what pkg-config says (Homebrew's libraries are outside the default paths), else -lname
    for (int i = 0; libraries && i < libraries->count; i++) {
        if (!add_pkg_config_flags(&args, libraries->names[i])) {
            size_t size = strlen(libraries->names[i]) + sizeof("-l");
            char* flag = malloc(size);
            if (!flag) {
                fprintf(stderr, "Out of memory\n");
                exit(1);
            }
            snprintf(flag, size, "-l%s", libraries->names[i]);
            add_arg(&args, flag);
            free(flag);
        }
    }
    int code = spawn_and_wait(args.items, true);
    free_args(&args);

    if (code == -1) {
        if (errno == ENOENT) {
            fprintf(stderr, "wlang: C compiler '%s' not found (use --cc or set CC)\n", cc);
        } else {
            fprintf(stderr, "wlang: can't run C compiler '%s': %s\n", cc, strerror(errno));
        }
        return false;
    }
    if (code != 0) {
        if (has_ext || (libraries && libraries->count > 0)) {
            fprintf(stderr, "wlang: the C compiler failed. Check that each ext fun is declared as C has it "
                            "(num is C's int, real its float, bool its bool, str a const char*) and each ext lib "
                            "is installed.\n");
        } else {
            fprintf(stderr, "wlang: the C compiler rejected the generated code. This is a bug in wlang, please report it.\n");
        }
        return false;
    }
    return true;
}

int run_program(const char* path, char* const args[], int arg_count) {
    char** argv = malloc(sizeof(char*) * (arg_count + 2));
    argv[0] = (char*)path;
    for (int i = 0; i < arg_count; i++) {
        argv[i + 1] = args[i];
    }
    argv[arg_count + 1] = NULL;

    int code = spawn_and_wait(argv, false);
    if (code == -1) {
        fprintf(stderr, "wlang: can't run '%s': %s\n", path, strerror(errno));
    }
    free(argv);
    return code;
}

char* make_temp_dir(void) {
    const char* tmp = getenv("TMPDIR");
    if (!tmp || !*tmp) {
        tmp = "/tmp";
    }

    char* dir = path_join(tmp, "wlang-XXXXXX");
    if (!mkdtemp(dir)) {
        fprintf(stderr, "wlang: can't create a temporary directory in '%s': %s\n", tmp, strerror(errno));
        free(dir);
        return NULL;
    }
    return dir;
}

// the directory only ever holds plain files wlang (and the C compiler) wrote
void remove_temp_dir(const char* dir) {
    DIR* handle = opendir(dir);
    if (handle) {
        struct dirent* entry;
        while ((entry = readdir(handle)) != NULL) {
            if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
                continue;
            }
            char* path = path_join(dir, entry->d_name);
            unlink(path);
            free(path);
        }
        closedir(handle);
    }
    rmdir(dir);
}
