/* Find executables before forking so a failed search consumes no job slot. */

#include <err.h>
#include <errno.h>
#include <fcntl.h>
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
    return faccessat(AT_FDCWD, file, X_OK, AT_EACCESS) == 0;
}

static char *copy_search_path(void) {
    const char *path = getenv("PATH");

    if (path != nullptr) {
        return must(strdup(path));
    }

    size_t size = confstr(_CS_PATH, nullptr, 0);
    if (size == 0) {
        return must(strdup("/usr/bin:/bin"));
    }
    char *buf = must(malloc(size));
    if (confstr(_CS_PATH, buf, size) == 0) {
        errx(1, "cannot read the default PATH");
    }
    return buf;
}

static int exec_error_status(int error) {
    return error == ENOENT || error == ENOTDIR ? 127 : 126;
}

/*
 * An empty PATH entry names the current directory. If the search fails,
 * preserve the last error other than ENOENT or ENOTDIR.
 */
static char *find_executable(const char *name) {
    if (strchr(name, '/') != nullptr) {
        return executable(name) ? must(strdup(name)) : nullptr;
    }

    char *path = copy_search_path();
    char *rest = path;
    int error = ENOENT;

    for (char *dir = strsep(&rest, ":"); dir != nullptr;
         dir = strsep(&rest, ":")) {
        char *file = nullptr;
        if (asprintf(&file, "%s/%s", *dir != '\0' ? dir : ".", name) == -1) {
            err(1, nullptr);
        }
        if (executable(file)) {
            free(path);
            return file;
        }
        if (exec_error_status(errno) == 126) {
            error = errno;
        }
        free(file);
    }

    free(path);
    errno = error;
    return nullptr;
}

int run_external(const struct cmd *c) {
    const char *name = c->argv[0];
    char *file = find_executable(name);
    if (file != nullptr) {
        int status = job_start(file, c);
        free(file);
        return status;
    }

    int status = exec_error_status(errno);
    if (status == 127) {
        fprintf(stderr, "%s: Command not found\n", name);
    } else {
        warn("%s", name);
    }
    return status;
}

/*
 * Use execv so executable text without a shebang fails with ENOEXEC.
 * execvp and execlp may run that text through a shell.
 */
void exec_program(const char *file, char *const argv[]) {
    execv(file, argv);
    int error = errno;
    warn("%s", argv[0]);
    _exit(exec_error_status(error));
}
