#ifndef PROCESS_H
#define PROCESS_H

#define MAX_PROCS 4096
#define NAME_LEN 64

// Process states
#define STATE_NEW        0
#define STATE_RUNNING    1   // running or ready, the OS does not tell us which one
#define STATE_WAITING    2   // waiting for an event (I/O, timer, ...)
#define STATE_SUSPENDED  3   // stopped by a user (Suspend button / SIGSTOP)
#define STATE_ZOMBIE     4   // finished, but the parent did not call wait() yet

// Ways to sort the list
#define SORT_PID     0
#define SORT_NAME    1
#define SORT_CPU     2
#define SORT_MEMORY  3

// Our small "PCB": everything we know about one process
struct Process {
    int pid;
    int ppid;                // pid of the parent
    char name[NAME_LEN];
    int state;
    int priority;
    int threads;             // -1 = not available
    long long memory;        // bytes in RAM, -1 = not available
    long long cpuTime;       // total CPU time used in ms, -1 = not available
    long long startTime;     // when it started (seconds since 1970), 0 = not available
    double cpuPercent;       // CPU usage since the last refresh (100 = one full core)
    int parent;              // index of the parent in procs[], -1 = no parent in the list
    int isNew;               // 1 = it appeared in the last refresh
};

// the list that everybody uses (filled by refreshProcesses)
extern struct Process procs[MAX_PROCS];
extern int procCount;

// the tree, filled by buildTree(): procs[treeOrder[k]] is drawn at depth treeDepth[k]
extern int treeOrder[MAX_PROCS];
extern int treeDepth[MAX_PROCS];
extern int treeCount;

// ---------- os_windows.c ----------
int osGetProcesses(struct Process list[], int max);
int osTerminate(int pid);
int osSuspend(int pid);
int osResume(int pid);
int osMyPid(void);
int osCpuCount(void);
long long osTimeMs(void);
void osSleep(int ms);
const char* osName(void);
const char* osPriorityNote(void);

// ---------- process.c (the same on every OS) ----------
void refreshProcesses(void);
void sortProcesses(int by);
int findProcess(int pid);
int countChildren(int i);
int matchesSearch(int i, const char text[]);
void buildTree(int start);
int collectTree(int i, int list[], int count, int depth);
int isProtected(int pid);
int terminateProcess(int pid, char message[]);
int suspendProcess(int pid, char message[]);
int resumeProcess(int pid, char message[]);
int killTree(int pid, char message[]);
const char* stateName(int state);
void formatMemory(long long bytes, char out[]);
void formatDuration(long long seconds, char out[]);

#endif
