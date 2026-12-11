// =====================================================================
//  The Windows part: every function here talks to the OS (Win32 API).
// =====================================================================
#undef UNICODE          // use the normal char versions of the Windows functions
#undef _UNICODE
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <string.h>
#include "process.h"

// Windows has no simple call that says "this process is suspended",
// so we remember the processes that WE suspended.
int suspendedPids[256];
int suspendedCount = 0;

int isSuspended(int pid) {
    for (int i = 0; i < suspendedCount; i++)
        if (suspendedPids[i] == pid)
            return 1;
    return 0;
}

void forgetSuspended(int pid) {
    for (int i = 0; i < suspendedCount; i++) {
        if (suspendedPids[i] == pid) {
            suspendedPids[i] = suspendedPids[suspendedCount - 1];
            suspendedCount--;
            return;
        }
    }
}

// FILETIME counts 100-nanosecond steps, this turns it into milliseconds
long long fileTimeToMs(FILETIME t) {
    ULARGE_INTEGER x;
    x.LowPart = t.dwLowDateTime;
    x.HighPart = t.dwHighDateTime;
    return (long long)(x.QuadPart / 10000);
}

int osGetProcesses(struct Process list[], int max) {
    // A "snapshot" is a copy of the process list at this moment
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return 0;

    PROCESSENTRY32 entry;
    entry.dwSize = sizeof(entry);
    int count = 0;

    if (Process32First(snap, &entry)) {
        do {
            if (count >= max)
                break;
            struct Process *p = &list[count];
            p->pid = (int)entry.th32ProcessID;
            p->ppid = (int)entry.th32ParentProcessID;
            strncpy(p->name, entry.szExeFile, NAME_LEN - 1);
            p->name[NAME_LEN - 1] = '\0';
            p->threads = (int)entry.cntThreads;
            p->priority = (int)entry.pcPriClassBase;
            p->memory = -1;
            p->cpuTime = -1;
            p->startTime = 0;
            if (isSuspended(p->pid))
                p->state = STATE_SUSPENDED;
            else
                p->state = STATE_RUNNING;     // Windows Task Manager also says "Running"

            // Resource usage: we must "open" the process first.
            // System processes refuse, so they stay "-".
            HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ, FALSE, p->pid);
            if (h == NULL)
                h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, p->pid);
            if (h != NULL) {
                PROCESS_MEMORY_COUNTERS mem;
                if (GetProcessMemoryInfo(h, &mem, sizeof(mem)))
                    p->memory = (long long)mem.WorkingSetSize;

                FILETIME created, exited, kernelTime, userTime;
                if (GetProcessTimes(h, &created, &exited, &kernelTime, &userTime)) {
                    p->cpuTime = fileTimeToMs(kernelTime) + fileTimeToMs(userTime);
                    // Windows counts from the year 1601, we count from 1970
                    p->startTime = fileTimeToMs(created) / 1000 - 11644473600LL;
                }
                CloseHandle(h);
            }
            count++;
        } while (Process32Next(snap, &entry));
    }
    CloseHandle(snap);
    return count;
}

int osTerminate(int pid) {
    HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (h == NULL)
        return 0;
    int ok = TerminateProcess(h, 1);
    CloseHandle(h);
    if (ok)
        forgetSuspended(pid);
    return ok;
}

// Windows suspends threads, not processes.
// So we go over all threads in the system and pause the ones of this process.
int pauseThreads(int pid, int pause) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return 0;

    THREADENTRY32 t;
    t.dwSize = sizeof(t);
    int done = 0;
    if (Thread32First(snap, &t)) {
        do {
            if ((int)t.th32OwnerProcessID == pid) {
                HANDLE th = OpenThread(THREAD_SUSPEND_RESUME, FALSE, t.th32ThreadID);
                if (th != NULL) {
                    DWORD result;
                    if (pause)
                        result = SuspendThread(th);
                    else
                        result = ResumeThread(th);
                    if (result != (DWORD)-1)
                        done++;
                    CloseHandle(th);
                }
            }
        } while (Thread32Next(snap, &t));
    }
    CloseHandle(snap);
    return done > 0;
}

int osSuspend(int pid) {
    if (!pauseThreads(pid, 1))
        return 0;
    if (suspendedCount < 256) {
        suspendedPids[suspendedCount] = pid;
        suspendedCount++;
    }
    return 1;
}

int osResume(int pid) {
    if (!pauseThreads(pid, 0))
        return 0;
    forgetSuspended(pid);
    return 1;
}

int osMyPid() {
    return (int)GetCurrentProcessId();
}

int osCpuCount() {
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    return (int)info.dwNumberOfProcessors;
}

long long osTimeMs() {
    return (long long)GetTickCount64();
}

void osSleep(int ms) {
    Sleep(ms);
}

const char* osName() {
    return "Windows";
}

const char* osPriorityNote() {
    return "base priority: bigger number = more important (8 = normal)";
}
