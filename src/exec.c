/*
 * Resolve programs before fork so a failed lookup never takes a job slot.
 * Searching PATH here lets the child use execv(3) and report ENOEXEC
 * directly.  An empty PATH component names the current directory.
 */

#include <err.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "tsh.h"

static bool executable(const char *file) {
    struct stat st = {};

    if (stat(file, &st) == -1) {
        return false;
    }
    if (!S_ISREG(st.st_mode)) {
        errno = S_ISDIR(st.st_mode) ? EISDIR : EACCES;
        return false;
    }
    return access(file, X_OK) == 0;
}

static char *search_path(void) {
    const char *path = getenv("PATH");

    if (path != nullptr) {
        return must(strdup(path));
    }
    size_t size = confstr(_CS_PATH, nullptr, 0);
    if (size == 0) {
        return must(strdup("/usr/bin:/bin"));
    }
    char *buf = must(malloc(size));
    confstr(_CS_PATH, buf, size);
    return buf;
}

static int exec_status(int error) {
    return error == ENOENT || error == ENOTDIR ? 127 : 126;
}

/* Return an owned path, or set *status and report the lookup error. */
char *lookup(const char *name, int *status) {
    if (strchr(name, '/') != nullptr) {
        if (executable(name)) {
            return must(strdup(name));
        }
        *status = exec_status(errno);
        warn("%s", name);
        return nullptr;
    }

    char *path = search_path();
    char *rest = path;
    char *file = nullptr;
    int error = ENOENT;
    for (char *dir = strsep(&rest, ":"); dir != nullptr;
         dir = strsep(&rest, ":")) {
        if (asprintf(&file, "%s/%s", *dir != '\0' ? dir : ".", name) == -1) {
            err(1, nullptr);
        }
        if (executable(file)) {
            break;
        }
        if (exec_status(errno) == 126) {
            error = errno;
        }
        free(file);
        file = nullptr;
    }
    free(path);
    if (file == nullptr) {
        *status = exec_status(error);
        warnx("%s: %s", name,
              *status == 127 ? "command not found" : strerror(error));
    }
    return file;
}

void execute(const char *file, char *const argv[]) {
    execv(file, argv);
    int error = errno;
    warn("%s", argv[0]);
    _exit(exec_status(error));
}
