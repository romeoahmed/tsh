/*
 * Finding and executing programs.
 *
 * Programs are looked up before fork, so a missing command is reported by
 * the shell and never becomes a job.  The search is ours because execvp(3)
 * falls back to /bin/sh on ENOEXEC, and tsh must not run a system shell.
 *
 * A name with a slash is used as is; others are searched for in PATH,
 * where an empty entry is the current directory.  Without PATH, the
 * default from confstr(3) is used.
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

/* Return the file to run for name, or say why there is none. */
char *lookup(const char *name) {
    if (strchr(name, '/') != nullptr) {
        if (executable(name)) {
            return must(strdup(name));
        }
        warn("%s", name);
        return nullptr;
    }

    char *path = search_path();
    char *rest = path;
    char *file = nullptr;
    for (char *dir = strsep(&rest, ":"); dir != nullptr;
         dir = strsep(&rest, ":")) {
        if (asprintf(&file, "%s/%s", *dir != '\0' ? dir : ".", name) == -1) {
            err(1, nullptr);
        }
        if (executable(file)) {
            break;
        }
        free(file);
        file = nullptr;
    }
    free(path);
    if (file == nullptr) {
        warnx("%s: command not found", name);
    }
    return file;
}

/* Replace the child with file, or exit as shells do: 127 or 126. */
void execute(const char *file, char *const argv[]) {
    execv(file, argv);
    int error = errno;
    warn("%s", argv[0]);
    _exit(error == ENOENT ? 127 : 126);
}
