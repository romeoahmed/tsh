/*
 * Finding and executing programs.
 *
 * The program is looked up in the shell before anything is forked, so a
 * missing command is reported once, by the shell, and never becomes a
 * job.  The search is ours and not execvp(3)'s because execvp runs a
 * file with /bin/sh when execve fails with ENOEXEC, and tsh must not run
 * a system shell.
 *
 * Names containing a slash are used as they are.  Other names are looked
 * for in each directory of PATH, where an empty entry is the current
 * directory.  Without PATH the system default from confstr(3) is used.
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
char *lookup(const char name[static 1]) {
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
    for (char *dir; (dir = strsep(&rest, ":")) != nullptr;) {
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

/*
 * Replace the child with the program.  If that fails, exit the way
 * shells do: 127 if the file is gone, 126 if it cannot be run.
 */
void execute(const char file[static 1], char *const argv[]) {
    execv(file, argv);
    int error = errno;
    warn("%s", argv[0]);
    _exit(error == ENOENT ? 127 : 126);
}
