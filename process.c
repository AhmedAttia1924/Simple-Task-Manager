#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "process.h"

// This file does not call the OS directly.
// It only uses the os... functions, so it is the same on Windows and Mac.

struct Process procs[MAX_PROCS];
int procCount = 0;

int treeOrder[MAX_PROCS];
int treeDepth[MAX_PROCS];
int treeCount = 0;

// the list from the last refresh, used to calculate CPU usage
struct Process oldProcs[MAX_PROCS];
int oldCount = 0;
long long lastRefreshMs = 0;

int findProcess(int pid) {
    for (int i = 0; i < procCount; i++)
        if (procs[i].pid == pid)
            return i;
    return -1;
}

// Finds the parent of every process (its index in procs[]).
// Must run again after sorting, because sorting moves the processes.
void linkParents() {
    for (int i = 0; i < procCount; i++) {
        int j = findProcess(procs[i].ppid);
        procs[i].parent = j;
        if (j == i)
            procs[i].parent = -1;   // pid 0 says it is its own parent
        // If the "parent" started after the child, the real parent died
        // and the OS gave its pid to a new process. So this child is an orphan.
        if (j != -1 && procs[i].startTime != 0 && procs[j].startTime > procs[i].startTime)
            procs[i].parent = -1;
    }
}

void refreshProcesses() {
    // keep the old list so we can compare CPU times
    for (int i = 0; i < procCount; i++)
        oldProcs[i] = procs[i];
    oldCount = procCount;

    long long now = osTimeMs();
    long long passedMs = now - lastRefreshMs;

    procCount = osGetProcesses(procs, MAX_PROCS);

    // CPU usage = how much CPU time the process used / how much real time passed
    for (int i = 0; i < procCount; i++) {
        procs[i].cpuPercent = 0;
        procs[i].isNew = (oldCount > 0);     // on the first refresh nothing is "new"
        for (int j = 0; j < oldCount; j++) {
            if (oldProcs[j].pid == procs[i].pid && oldProcs[j].startTime == procs[i].startTime) {
                procs[i].isNew = 0;
                if (procs[i].cpuTime >= 0 && oldProcs[j].cpuTime >= 0 && passedMs > 0)
                    procs[i].cpuPercent = (procs[i].cpuTime - oldProcs[j].cpuTime) * 100.0 / passedMs;
                break;
            }
        }
        if (procs[i].cpuPercent < 0)
            procs[i].cpuPercent = 0;
    }
    lastRefreshMs = now;
    linkParents();
}

// returns 1 if process a should come before process b
// (pointers, so the big structs are not copied every time)
int comesBefore(struct Process *a, struct Process *b, int by) {
    if (by == SORT_NAME) {
        // compare without caring about capital letters
        for (int k = 0; a->name[k] != '\0' || b->name[k] != '\0'; k++) {
            int ca = tolower((unsigned char)a->name[k]);
            int cb = tolower((unsigned char)b->name[k]);
            if (ca != cb)
                return ca < cb;
        }
        return a->pid < b->pid;
    }
    if (by == SORT_CPU) {
        if (a->cpuPercent != b->cpuPercent)
            return a->cpuPercent > b->cpuPercent;
        return a->pid < b->pid;
    }
    if (by == SORT_MEMORY) {
        if (a->memory != b->memory)
            return a->memory > b->memory;
        return a->pid < b->pid;
    }
    return a->pid < b->pid;   // SORT_PID
}

// Insertion sort: simple and fast enough for a few thousand processes
void sortProcesses(int by) {
    for (int i = 1; i < procCount; i++) {
        struct Process p = procs[i];
        int j = i - 1;
        while (j >= 0 && comesBefore(&p, &procs[j], by)) {
            procs[j + 1] = procs[j];
            j--;
        }
        procs[j + 1] = p;
    }
    linkParents();
}

int countChildren(int i) {
    int count = 0;
    for (int j = 0; j < procCount; j++)
        if (procs[j].parent == i)
            count++;
    return count;
}

// Search by name (any part of it, small or capital letters) or by exact PID
int matchesSearch(int i, const char text[]) {
    if (text[0] == '\0')
        return 1;

    int isNumber = 1;
    for (int k = 0; text[k] != '\0'; k++)
        if (!isdigit((unsigned char)text[k]))
            isNumber = 0;
    if (isNumber && procs[i].pid == atoi(text))
        return 1;

    char name[NAME_LEN], find[NAME_LEN];
    int k;
    for (k = 0; procs[i].name[k] != '\0' && k < NAME_LEN - 1; k++)
        name[k] = tolower((unsigned char)procs[i].name[k]);
    name[k] = '\0';
    for (k = 0; text[k] != '\0' && k < NAME_LEN - 1; k++)
        find[k] = tolower((unsigned char)text[k]);
    find[k] = '\0';
    return strstr(name, find) != NULL;
}

// ---------------- process tree ----------------

void addToTree(int i, int depth) {
    if (depth > 60 || treeCount >= MAX_PROCS)   // safety, the tree is never this deep
        return;
    treeOrder[treeCount] = i;
    treeDepth[treeCount] = depth;
    treeCount++;
    for (int j = 0; j < procCount; j++)
        if (procs[j].parent == i)
            addToTree(j, depth + 1);
}

// start = index of a process to show only its subtree, or -1 for the whole tree
void buildTree(int start) {
    treeCount = 0;
    if (start != -1) {
        addToTree(start, 0);
        return;
    }
    // processes with no parent in the list are the roots (and the orphans)
    for (int i = 0; i < procCount; i++)
        if (procs[i].parent == -1)
            addToTree(i, 0);
}

// Puts process i and all its children, grandchildren, ... in list[].
// Children are added BEFORE their parent, so we can kill them first.
int collectTree(int i, int list[], int count, int depth) {
    if (depth > 60)
        return count;
    for (int j = 0; j < procCount; j++)
        if (procs[j].parent == i)
            count = collectTree(j, list, count, depth + 1);
    list[count] = i;
    return count + 1;
}

// ---------------- actions ----------------

// We don't let the user kill the system, this program, or the terminal that runs it
int isProtected(int pid) {
    if (pid <= 4 || pid == osMyPid())
        return 1;
    int me = findProcess(osMyPid());
    if (me != -1 && procs[me].ppid == pid)
        return 1;
    return 0;
}

// All these return 1 if it worked, and write a message for the user

int terminateProcess(int pid, char message[]) {
    int i = findProcess(pid);
    if (i == -1) {
        sprintf(message, "No process with PID %d.", pid);
        return 0;
    }
    if (isProtected(pid)) {
        sprintf(message, "%s (PID %d) is protected, we won't kill it.", procs[i].name, pid);
        return 0;
    }
    if (!osTerminate(pid)) {
        sprintf(message, "Could not terminate %s (PID %d). It may belong to the system or another user.", procs[i].name, pid);
        return 0;
    }
    sprintf(message, "Terminated %s (PID %d).", procs[i].name, pid);
    return 1;
}

int suspendProcess(int pid, char message[]) {
    int i = findProcess(pid);
    if (i == -1) {
        sprintf(message, "No process with PID %d.", pid);
        return 0;
    }
    if (isProtected(pid)) {
        sprintf(message, "%s (PID %d) is protected, we won't suspend it.", procs[i].name, pid);
        return 0;
    }
    if (procs[i].state == STATE_SUSPENDED) {
        sprintf(message, "%s (PID %d) is already suspended.", procs[i].name, pid);
        return 0;
    }
    if (!osSuspend(pid)) {
        sprintf(message, "Could not suspend %s (PID %d). It may belong to the system or another user.", procs[i].name, pid);
        return 0;
    }
    procs[i].state = STATE_SUSPENDED;
    sprintf(message, "Suspended %s (PID %d).", procs[i].name, pid);
    return 1;
}

int resumeProcess(int pid, char message[]) {
    int i = findProcess(pid);
    if (i == -1) {
        sprintf(message, "No process with PID %d.", pid);
        return 0;
    }
    if (procs[i].state != STATE_SUSPENDED) {
        sprintf(message, "%s (PID %d) is not suspended.", procs[i].name, pid);
        return 0;
    }
    if (!osResume(pid)) {
        sprintf(message, "Could not resume %s (PID %d).", procs[i].name, pid);
        return 0;
    }
    procs[i].state = STATE_RUNNING;
    sprintf(message, "Resumed %s (PID %d).", procs[i].name, pid);
    return 1;
}

// Cascading termination: kill the children first, then the parent
int killTree(int pid, char message[]) {
    int i = findProcess(pid);
    if (i == -1) {
        sprintf(message, "No process with PID %d.", pid);
        return 0;
    }
    int list[MAX_PROCS];
    int count = collectTree(i, list, 0, 0);

    // stop if the tree has something we must not kill (like this program)
    for (int k = 0; k < count; k++) {
        if (isProtected(procs[list[k]].pid)) {
            sprintf(message, "The tree of %s has a protected process (%s, PID %d), we won't kill it.",
                    procs[i].name, procs[list[k]].name, procs[list[k]].pid);
            return 0;
        }
    }

    int killed = 0;
    for (int k = 0; k < count; k++)
        if (osTerminate(procs[list[k]].pid))
            killed++;

    sprintf(message, "Killed %d of %d processes in the tree of %s (PID %d).", killed, count, procs[i].name, pid);
    return killed > 0;
}

// ---------------- text helpers ----------------

const char* stateName(int state) {
    if (state == STATE_NEW) return "New";
    if (state == STATE_RUNNING) return "Running";
    if (state == STATE_WAITING) return "Waiting";
    if (state == STATE_SUSPENDED) return "Suspended";
    if (state == STATE_ZOMBIE) return "Zombie";
    return "?";
}

void formatMemory(long long bytes, char out[]) {
    if (bytes < 0)
        sprintf(out, "-");
    else if (bytes >= 1024LL * 1024 * 1024)
        sprintf(out, "%.2f GB", bytes / (1024.0 * 1024 * 1024));
    else if (bytes >= 1024 * 1024)
        sprintf(out, "%.1f MB", bytes / (1024.0 * 1024));
    else
        sprintf(out, "%.0f KB", bytes / 1024.0);
}

void formatDuration(long long seconds, char out[]) {
    int s = (int)seconds;
    if (s < 0)
        s = 0;
    if (s >= 86400)
        sprintf(out, "%dd %dh", s / 86400, (s % 86400) / 3600);
    else if (s >= 3600)
        sprintf(out, "%dh %dm", s / 3600, (s % 3600) / 60);
    else if (s >= 60)
        sprintf(out, "%dm %ds", s / 60, s % 60);
    else
        sprintf(out, "%ds", s);
}
