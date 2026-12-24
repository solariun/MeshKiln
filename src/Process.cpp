// SPDX-License-Identifier: MIT
#include "Process.h"

#include <cerrno>
#include <csignal>
#include <ctime>
#include <fcntl.h>
#include <mutex>
#include <poll.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif

namespace mk {

namespace {
double now() { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
}

ProcessResult runProcess(const std::vector<std::string>& argv, int niceness, double timeout,
                         const std::atomic<bool>& stop, const std::function<void(const std::string&)>& onLine) {
    ProcessResult r = {false, false, false, -1, 0};
    // Programs start one after another: a child forked between pipe() and FD_CLOEXEC would keep the
    // other's pipe open, and that one would seem to run until both have ended.
    static std::mutex starting;
    std::unique_lock<std::mutex> alone(starting);
    int fd[2];
    if (argv.empty() || pipe(fd) != 0) return r;
    fcntl(fd[0], F_SETFD, FD_CLOEXEC);
    fcntl(fd[1], F_SETFD, FD_CLOEXEC);
    // Everything the child needs is ready before fork: other threads may hold locks.
    std::vector<char*> args;
    for (size_t i = 0; i < argv.size(); ++i) args.push_back(const_cast<char*>(argv[i].c_str()));
    args.push_back(NULL);
    const int nul = open("/dev/null", O_RDONLY | O_CLOEXEC);
    const pid_t pid = fork();
    if (pid == 0) {
        setpgid(0, 0);
#ifdef __linux__
        prctl(PR_SET_PDEATHSIG, SIGKILL);
#endif
        if (niceness > 0) setpriority(PRIO_PROCESS, 0, niceness);
        signal(SIGPIPE, SIG_DFL);
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        dup2(nul, 0); dup2(fd[1], 1); dup2(fd[1], 2);
        execv(args[0], &args[0]);
        const char msg[] = "cannot start the program\n";
        ssize_t n = write(2, msg, sizeof msg - 1);
        (void)n;
        _exit(127);
    }
    alone.unlock();
    close(fd[1]);
    if (nul >= 0) close(nul);
    if (pid < 0) { close(fd[0]); return r; }
    setpgid(pid, pid);
    r.started = true;
    const double t0 = now();
    double killed = 0;
    bool forced = false, open = true, reaped = false;
    int status = 0;
    std::string line;
    char buf[4096];
    while (!reaped) {
        struct pollfd p = {fd[0], POLLIN, 0};
        if (open) {
            if (poll(&p, 1, 200) > 0) {
                const ssize_t n = read(fd[0], buf, sizeof buf);
                if (n > 0) for (ssize_t i = 0; i < n; ++i) {
                    if (buf[i] == '\n' || buf[i] == '\r') { if (!line.empty()) onLine(line); line.clear(); }
                    else if (line.size() < 2000) line += buf[i];
                }
                else if (n == 0 || errno != EINTR) open = false;
            }
        } else usleep(50000);
        const double t = now();
        if (killed == 0 && (stop || t - t0 > timeout)) {
            (stop ? r.stopped : r.timedOut) = true;
            kill(-pid, SIGTERM);
            killed = t;
        } else if (killed > 0 && !forced && t - killed > 5) { kill(-pid, SIGKILL); forced = true; }
        if ((!open || killed > 0) && waitpid(pid, &status, WNOHANG) == pid) reaped = true;
    }
    if (!line.empty()) onLine(line);
    close(fd[0]);
    if (WIFEXITED(status)) r.code = WEXITSTATUS(status);
    if (WIFSIGNALED(status)) r.signal = WTERMSIG(status);
    return r;
}

}  // namespace mk
