// =====================================================================
//  demo_family: a small "family" of processes to try the task manager on.
//
//  parent  (waits forever)
//    +-- busy    child: CPU-bound, uses 100% of one core
//    +-- sleepy  child: wakes up every second, almost no CPU (waiting)
//    +-- zombie  child (Mac only): exits at once, the parent never calls wait()
//
//  Mac uses fork()
//  Windows uses CreateProcess()
// =====================================================================
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#undef UNICODE
#undef _UNICODE
#include <windows.h>
#else
#include <unistd.h>
#endif

volatile unsigned long counter = 0;

void busyWork() {
    while (1)
        counter++;              // never sleeps -> always running
}

void sleepyWork() {
    while (1) {
#ifdef _WIN32
        Sleep(1000);
#else
        sleep(1);               // most of the time waiting
#endif
    }
}

#ifdef _WIN32

// Starts this same .exe again, with "busy" or "sleepy" after its name
int startChild(const char role[]) {
    char path[MAX_PATH], command[MAX_PATH + 20];
    GetModuleFileName(NULL, path, MAX_PATH);
    sprintf(command, "\"%s\" %s", path, role);

    STARTUPINFO si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));
    if (!CreateProcess(NULL, command, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        printf("CreateProcess failed (%lu)\n", GetLastError());
        return -1;
    }
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (int)pi.dwProcessId;
}

int main(int argc, char *argv[]) {
    if (argc > 1 && strcmp(argv[1], "busy") == 0)
        busyWork();
    if (argc > 1 && strcmp(argv[1], "sleepy") == 0)
        sleepyWork();

    printf("Parent       PID %lu\n", GetCurrentProcessId());
    printf("Busy child   PID %d\n", startChild("busy"));
    printf("Sleepy child PID %d\n", startChild("sleepy"));
    printf("\nOpen the task manager and search for \"demo_family\".\n");
    printf("Close this window or use 'Kill tree' to stop all of them.\n");
    sleepyWork();
    return 0;
}

#else

int main() {
    setbuf(stdout, NULL);       // print right away, so fork() does not copy half-printed text
    printf("Parent       PID %d\n", getpid());

    int busy = fork();          // fork() returns 0 inside the child
    if (busy == 0)
        busyWork();
    printf("Busy child   PID %d\n", busy);

    int sleepy = fork();
    if (sleepy == 0)
        sleepyWork();
    printf("Sleepy child PID %d\n", sleepy);

    int zombie = fork();
    if (zombie == 0)
        exit(0);                // ends now; we never call wait(), so it stays a zombie
    printf("Zombie child PID %d\n", zombie);

    printf("\nOpen the task manager and search for \"demo_family\".\n");
    printf("Press Ctrl+C here or use 'Kill tree' to stop all of them.\n");
    sleepyWork();
    return 0;
}

#endif
