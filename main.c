#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "process.h"

// Reads a whole number, asks again if the user types letters
int readInt(const char message[]) {
    int x;
    printf("%s", message);
    while (scanf("%d", &x) != 1) {
        if (feof(stdin))            // input closed, nothing more to read
            exit(0);
        int c;
        while ((c = getchar()) != '\n' && c != EOF)
            ;                       // throw away the wrong input
        printf("Please enter a number: ");
    }
    return x;
}

void readText(const char message[], char text[]) {
    printf("%s", message);
    if (scanf(" %63[^\n]", text) != 1)
        exit(0);
}

int askYesNo(const char message[]) {
    char answer[64];
    readText(message, answer);
    return answer[0] == 'y' || answer[0] == 'Y';
}

// Refresh twice with a short pause, so the CPU % is measured right now
void measure() {
    printf("Measuring CPU usage...\n");
    refreshProcesses();
    osSleep(500);
    refreshProcesses();
}

void printHeader() {
    printf("\n%-7s %-7s %-30s %-10s %7s %10s %7s\n", "PID", "PARENT", "NAME", "STATE", "CPU %", "MEMORY", "THREADS");
    printf("------- ------- ------------------------------ ---------- ------- ---------- -------\n");
}

void printRow(int i) {
    char mem[32], threads[16];
    formatMemory(procs[i].memory, mem);
    if (procs[i].threads >= 0)
        sprintf(threads, "%d", procs[i].threads);
    else
        sprintf(threads, "-");
    printf("%-7d %-7d %-30.30s %-10s %7.1f %10s %7s\n", procs[i].pid, procs[i].ppid, procs[i].name,
           stateName(procs[i].state), procs[i].cpuPercent, mem, threads);
}

void listMenu() {
    printf("\nSort by: 1) CPU   2) Memory   3) PID   4) Name\n");
    int choice = readInt("Choice: ");
    int count = readInt("How many processes to show (0 = all): ");
    measure();

    if (choice == 2) sortProcesses(SORT_MEMORY);
    else if (choice == 3) sortProcesses(SORT_PID);
    else if (choice == 4) sortProcesses(SORT_NAME);
    else sortProcesses(SORT_CPU);

    if (count <= 0 || count > procCount)
        count = procCount;
    printHeader();
    for (int i = 0; i < count; i++)
        printRow(i);
    printf("\nShowing %d of %d processes. CPU 100%% = one full CPU core (this PC has %d cores).\n",
           count, procCount, osCpuCount());
}

void searchMenu() {
    char text[64];
    readText("Name or PID to search for: ", text);
    measure();
    sortProcesses(SORT_CPU);

    int found = 0;
    printHeader();
    for (int i = 0; i < procCount; i++) {
        if (matchesSearch(i, text)) {
            printRow(i);
            found++;
        }
    }
    printf("\n%d process(es) match \"%s\".\n", found, text);
}

void treeMenu() {
    int pid = readInt("Show the tree of which PID? (-1 = the whole tree, it is long): ");
    refreshProcesses();
    if (pid == -1) {
        buildTree(-1);
    } else {
        int i = findProcess(pid);
        if (i == -1) {
            printf("No process with PID %d.\n", pid);
            return;
        }
        buildTree(i);
    }

    printf("\n");
    for (int k = 0; k < treeCount; k++) {
        int i = treeOrder[k];
        for (int d = 0; d < treeDepth[k]; d++)
            printf("    ");
        if (treeDepth[k] > 0)
            printf("+-- ");
        printf("%s (%d)", procs[i].name, procs[i].pid);
        if (procs[i].state == STATE_SUSPENDED || procs[i].state == STATE_ZOMBIE)
            printf("  [%s]", stateName(procs[i].state));
        if (treeDepth[k] == 0 && procs[i].ppid > 0 && procs[i].parent == -1)
            printf("  [orphan: parent %d is gone]", procs[i].ppid);
        printf("\n");
    }
    printf("\n%d process(es) in this tree.\n", treeCount);
}

// Draws the 5 process states and marks the current one
void printStateLine(int state) {
    const char *names[5] = {"new", "ready", "running", "waiting", "terminated"};
    int mark = -1;
    if (state == STATE_NEW) mark = 0;
    if (state == STATE_RUNNING) mark = 2;
    if (state == STATE_WAITING || state == STATE_SUSPENDED) mark = 3;
    if (state == STATE_ZOMBIE) mark = 4;

    printf("  ");
    for (int k = 0; k < 5; k++) {
        if (k == mark)
            printf("[%s]", names[k]);
        else
            printf(" %s ", names[k]);
        if (k < 4)
            printf(" -> ");
    }
    printf("\n");
    if (state == STATE_RUNNING)
        printf("  (the OS only tells us it can run: running or ready)\n");
    if (state == STATE_SUSPENDED)
        printf("  (suspended by a user: waiting until someone resumes it)\n");
    if (state == STATE_ZOMBIE)
        printf("  (zombie: finished, but the parent did not call wait() yet)\n");
}

void detailsMenu() {
    int pid = readInt("PID: ");
    measure();
    int i = findProcess(pid);
    if (i == -1) {
        printf("No process with PID %d.\n", pid);
        return;
    }
    struct Process p = procs[i];
    char mem[32], text[64];

    printf("\n=============== PCB of %s ===============\n", p.name);
    printf("Process ID     : %d\n", p.pid);
    if (p.parent != -1)
        printf("Parent         : %s (%d)\n", procs[p.parent].name, p.ppid);
    else if (p.ppid > 0)
        printf("Parent         : %d (gone, so this is an orphan)\n", p.ppid);
    else
        printf("Parent         : none (first process)\n");
    printf("Children       : %d\n", countChildren(i));
    printf("State          : %s\n", stateName(p.state));
    printStateLine(p.state);
    printf("Priority       : %d   (%s)\n", p.priority, osPriorityNote());
    if (p.threads >= 0)
        printf("Threads        : %d\n", p.threads);
    else
        printf("Threads        : - (no access)\n");
    printf("CPU now        : %.1f %%\n", p.cpuPercent);
    if (p.cpuTime >= 0) {
        formatDuration(p.cpuTime / 1000, text);
        printf("CPU time used  : %s (%.2f seconds)\n", text, p.cpuTime / 1000.0);
    } else {
        printf("CPU time used  : - (no access)\n");
    }
    formatMemory(p.memory, mem);
    printf("Memory (RAM)   : %s\n", mem);
    if (p.startTime > 0) {
        time_t start = (time_t)p.startTime;
        struct tm *t = localtime(&start);
        formatDuration((long long)time(NULL) - p.startTime, text);
        printf("Started at     : %02d:%02d:%02d (running for %s)\n", t->tm_hour, t->tm_min, t->tm_sec, text);
    }
    printf("==========================================\n");
}

void actionMenu(int action) {
    char message[256];
    int pid = readInt("PID: ");
    refreshProcesses();
    int i = findProcess(pid);
    if (i == -1) {
        printf("No process with PID %d.\n", pid);
        return;
    }
    if (isProtected(pid)) {
        printf("%s (PID %d) is protected (system, this program or its terminal).\n", procs[i].name, pid);
        return;
    }

    if (action == 1) {
        suspendProcess(pid, message);
    } else if (action == 2) {
        resumeProcess(pid, message);
    } else if (action == 3) {
        printf("Terminate %s (PID %d)?\n", procs[i].name, pid);
        if (!askYesNo("Are you sure? (y/n): ")) {
            printf("Cancelled.\n");
            return;
        }
        terminateProcess(pid, message);
    } else {
        int list[MAX_PROCS];
        int count = collectTree(i, list, 0, 0);
        printf("These %d processes will be killed, children first:\n", count);
        for (int k = 0; k < count; k++)
            printf("  %d. %s (%d)\n", k + 1, procs[list[k]].name, procs[list[k]].pid);
        if (!askYesNo("Are you sure? (y/n): ")) {
            printf("Cancelled.\n");
            return;
        }
        killTree(pid, message);
    }
    printf("%s\n", message);
}

int main() {
    refreshProcesses();
    printf("=========================================\n");
    printf("        Simple Task Manager (%s)\n", osName());
    printf("=========================================\n");
    printf("This program is PID %d.\n", osMyPid());

    while (1) {
        printf("\n--------------- MENU ---------------\n");
        printf(" 1) List processes\n");
        printf(" 2) Search (by name or PID)\n");
        printf(" 3) Process tree\n");
        printf(" 4) Process details (PCB)\n");
        printf(" 5) Suspend a process\n");
        printf(" 6) Resume a process\n");
        printf(" 7) Terminate a process\n");
        printf(" 8) Kill a process tree (cascading termination)\n");
        printf(" 0) Exit\n");
        int choice = readInt("Choice: ");

        switch (choice) {
            case 1: listMenu(); break;
            case 2: searchMenu(); break;
            case 3: treeMenu(); break;
            case 4: detailsMenu(); break;
            case 5: actionMenu(1); break;
            case 6: actionMenu(2); break;
            case 7: actionMenu(3); break;
            case 8: actionMenu(4); break;
            case 0: printf("Bye!\n"); return 0;
            default: printf("Invalid choice.\n");
        }
    }
}
