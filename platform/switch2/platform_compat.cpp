#include <dlfcn.h>
#include <errno.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <syslog.h>
#include <unistd.h>

extern "C" {

#ifndef CORECLR_STATIC
void *mmap(void *address, size_t length, int protection, int flags, int fd, off_t offset)
{
    (void)protection;
    (void)fd;
    (void)offset;
    if (address || (flags & MAP_FIXED) || length == 0)
        return MAP_FAILED;
    void *result = nullptr;
    if (posix_memalign(&result, 4096, length) != 0)
        return MAP_FAILED;
    return result;
}

int munmap(void *address, size_t length)
{
    (void)length;
    free(address);
    return 0;
}

int mprotect(void *address, size_t length, int protection)
{
    (void)address;
    (void)length;
    (void)protection;
    return 0;
}

int madvise(void *address, size_t length, int advice)
{
    (void)address;
    (void)length;
    (void)advice;
    return 0;
}
#endif

int pthread_getaffinity_np(pthread_t thread, size_t size, cpu_set_t *set)
{
    (void)thread;
    if (size < sizeof(cpu_set_t))
        return -1;
    CPU_ZERO(set);
    for (int i = 0; i < 8; i++)
        CPU_SET(i, set);
    return 0;
}

#ifndef CORECLR_STATIC
void *dlopen(const char *filename, int flags)
{
    (void)filename;
    (void)flags;
    return nullptr;
}

int dlclose(void *handle)
{
    (void)handle;
    return 0;
}

void *dlsym(void *handle, const char *symbol)
{
    (void)handle;
    (void)symbol;
    return nullptr;
}

int dladdr(const void *address, Dl_info *info)
{
    (void)address;
    (void)info;
    return 0;
}

char *dlerror(void)
{
    static char message[] = "dynamic loading is unavailable on Switch 2";
    return message;
}

void openlog(const char *ident, int option, int facility)
{
    (void)ident;
    (void)option;
    (void)facility;
}

void closelog(void)
{
}

void syslog(int priority, const char *format, ...)
{
    (void)priority;
    (void)format;
}
#endif

void vsyslog(int priority, const char *format, va_list args)
{
    (void)priority;
    (void)format;
    (void)args;
}

#ifndef CORECLR_STATIC
int getrlimit(int resource, struct rlimit *limit)
{
    if (resource == RLIMIT_STACK && limit) {
        limit->rlim_cur = 8 * 1024 * 1024;
        limit->rlim_max = 8 * 1024 * 1024;
        return 0;
    }
    errno = ENOSYS;
    return -1;
}

int setrlimit(int resource, const struct rlimit *limit)
{
    (void)resource;
    (void)limit;
    errno = ENOSYS;
    return -1;
}

pid_t waitpid(pid_t pid, int *status, int options)
{
    (void)pid;
    (void)status;
    (void)options;
    errno = ENOSYS;
    return -1;
}
#endif

pid_t setsid(void)
{
    errno = ENOSYS;
    return -1;
}

int execvp(const char *file, char *const argv[])
{
    (void)file;
    (void)argv;
    errno = ENOSYS;
    return -1;
}

FILE *popen(const char *command, const char *type)
{
    (void)command;
    (void)type;
    errno = ENOSYS;
    return nullptr;
}

int pclose(FILE *stream)
{
    (void)stream;
    errno = ENOSYS;
    return -1;
}

#ifndef CORECLR_STATIC
int pipe(int pipefd[2])
{
    (void)pipefd;
    errno = ENOSYS;
    return -1;
}

int mkfifo(const char *pathname, mode_t mode)
{
    (void)pathname;
    (void)mode;
    errno = ENOSYS;
    return -1;
}

int sigaction(int signal, const struct sigaction *action, struct sigaction *old_action)
{
    (void)signal;
    (void)action;
    (void)old_action;
    return 0;
}
#endif

}
