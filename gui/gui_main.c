// =====================================================================
//  Simple Task Manager - GUI version (bonus part)
//
//  This file uses the SAME functions as the console program
//  (refreshProcesses, sortProcesses, buildTree, suspendProcess, ...).
//  It only draws them with raylib and turns mouse clicks into calls.
// =====================================================================
#include "raylib.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "../process.h"

// Everything is drawn on a fixed 1280 x 800 "virtual screen" and then
// scaled to fit the real window, so it works on any laptop screen.
#define VW 1280
#define VH 800
#define SUPERSAMPLE 2       // draw at 2x and shrink -> smooth edges
#define ROW_H 28
#define HISTORY 60          // seconds of CPU history in the graphs

// ---------------- colors ----------------
const Color C_BG      = {11, 14, 20, 255};
const Color C_PANEL   = {20, 25, 34, 255};
const Color C_PANEL2  = {30, 36, 48, 255};
const Color C_ZEBRA   = {23, 28, 38, 255};
const Color C_LINE    = {45, 52, 67, 255};
const Color C_TEXT    = {233, 237, 243, 255};
const Color C_MUTED   = {136, 146, 165, 255};
const Color C_DIM     = {86, 95, 113, 255};
const Color C_ACCENT  = {56, 189, 248, 255};
const Color C_GOOD    = {34, 197, 94, 255};
const Color C_WAIT    = {96, 165, 250, 255};
const Color C_WARN    = {245, 158, 11, 255};
const Color C_BAD     = {239, 68, 68, 255};
const Color C_ZOMBIE  = {217, 70, 239, 255};
const Color C_NEW     = {45, 212, 191, 255};
const Color AVATAR_COLORS[6] = {
    {59, 130, 246, 255}, {168, 85, 247, 255}, {236, 72, 153, 255},
    {20, 184, 166, 255}, {234, 179, 8, 255},  {249, 115, 22, 255}
};

// ---------------- layout ----------------
const Rectangle TABLE = {16, 120, 852, 642};
const Rectangle PANEL = {884, 76, 380, 686};
const float COL_PID = 32, COL_NAME = 98, COL_STATE = 426, COL_CPU = 534;
const float COL_MEM_RIGHT = 772, COL_THREADS_RIGHT = 840;

// ---------------- GUI state ----------------
Font fontR, fontB;

int viewTree = 0;               // 0 = list view, 1 = tree view
int sortBy = SORT_CPU;
char searchText[40] = "";
int selectedPid = -1;
int firstRow = 0;               // the first row shown (scrolling)
int draggingScroll = 0;
int paused = 0;
float refreshTimer = 0.5f;      // first real CPU numbers after half a second
float animTime = 0;             // seconds since the start, for animations

int rows[MAX_PROCS];            // the processes shown in the table (indexes in procs[])
int rowDepth[MAX_PROCS];        // how far right to draw the name (tree view)
int rowCount = 0;
int rowsDirty = 1;              // 1 = rows[] must be built again

float cpuHistory[HISTORY];      // CPU of the selected process
int cpuCount = 0;
float totalHistory[HISTORY];    // CPU of the whole computer
int totalCount = 0;
float barValue[65536];          // CPU bars move smoothly (indexed by pid)

char statusText[256] = "Click a process to see its PCB. Type anywhere to search.";
int statusError = 0;
float statusTimer = 0;

int confirmAction = 0;          // 0 = no dialog, 1 = terminate, 2 = kill tree
int confirmPid = -1;
int drawingDialog = 0;
int confirmList[MAX_PROCS];     // PIDs the dialog will kill, children first (PIDs, because the
                                // list is refreshed and re-sorted while the dialog is open)
int confirmCount = 0;
int selectedTreeSize = 1;       // how many processes "Kill tree" would kill
int scrollToSelected = 0;       // 1 = scroll to the selected row after the rows are rebuilt

// actions requested by buttons, done after drawing the frame
#define ACT_SUSPEND 1
#define ACT_RESUME 2
#define ACT_ASK_TERMINATE 3
#define ACT_ASK_KILLTREE 4
#define ACT_SELECT 5
#define ACT_TERMINATE 6
#define ACT_KILLTREE 7
int pendingAction = 0;
int pendingPid = -1;

// =====================================================================
//  Small helpers
// =====================================================================
void SetStatus(const char *text, int error) {
    strncpy(statusText, text, 255);
    statusText[255] = '\0';
    statusError = error;
    statusTimer = 6;
}

void Txt(const char *s, float x, float y, float size, Color c, int bold) {
    DrawTextEx(bold ? fontB : fontR, s, (Vector2){x, y}, size, 0, c);
}

float TxtW(const char *s, float size, int bold) {
    return MeasureTextEx(bold ? fontB : fontR, s, size, 0).x;
}

void TxtRight(const char *s, float right, float y, float size, Color c, int bold) {
    Txt(s, right - TxtW(s, size, bold), y, size, c, bold);
}

void TxtCenter(const char *s, float cx, float y, float size, Color c, int bold) {
    Txt(s, cx - TxtW(s, size, bold) / 2, y, size, c, bold);
}

// Cuts a long text and adds "..." so it fits in maxW
const char* Fit(const char *s, float size, int bold, float maxW) {
    static char out[128];
    if (TxtW(s, size, bold) <= maxW)
        return s;
    strncpy(out, s, 120);
    out[120] = '\0';
    int n = strlen(out);
    while (n > 0) {
        out[n] = '\0';
        char test[140];
        sprintf(test, "%s...", out);
        if (TxtW(test, size, bold) <= maxW)
            break;
        n--;
    }
    strcat(out, "...");
    return out;
}

// draws the triangle in both orders, because raylib only shows one of them
void Tri(Vector2 a, Vector2 b, Vector2 c, Color col) {
    DrawTriangle(a, b, c, col);
    DrawTriangle(a, c, b, col);
}

void Arrow(float x1, float y1, float x2, float y2, Color c) {
    DrawLineEx((Vector2){x1, y1}, (Vector2){x2, y2}, 1.6f, c);
    float len = sqrtf((x2 - x1) * (x2 - x1) + (y2 - y1) * (y2 - y1));
    float dx = (x2 - x1) / len, dy = (y2 - y1) / len;
    Tri((Vector2){x2, y2},
        (Vector2){x2 - dx * 8 - dy * 4, y2 - dy * 8 + dx * 4},
        (Vector2){x2 - dx * 8 + dy * 4, y2 - dy * 8 - dx * 4}, c);
}

int Hover(Rectangle r) {
    if (confirmAction != 0 && !drawingDialog)   // the dialog blocks everything behind it
        return 0;
    return CheckCollisionPointRec(GetMousePosition(), r);
}

int Clicked(Rectangle r) {
    return Hover(r) && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
}

int Button(Rectangle r, const char *label, Color fill, Color textColor, int disabled) {
    int hover = !disabled && Hover(r);
    Color c = fill;
    if (disabled)
        c = C_PANEL2;
    else if (hover)
        c = ColorBrightness(fill, 0.15f);
    DrawRectangleRounded(r, 0.3f, 8, c);
    TxtCenter(label, r.x + r.width / 2, r.y + r.height / 2 - 9, 17, disabled ? C_DIM : textColor, 1);
    return hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
}

Color StateColor(int state) {
    if (state == STATE_RUNNING) return C_GOOD;
    if (state == STATE_WAITING) return C_WAIT;
    if (state == STATE_SUSPENDED) return C_WARN;
    if (state == STATE_ZOMBIE) return C_ZOMBIE;
    return C_NEW;
}

Color CpuColor(float cpu) {
    if (cpu >= 80) return C_BAD;
    if (cpu >= 30) return C_WARN;
    return C_GOOD;
}

// round icon with the first letter of the name, the color depends on the name
void Avatar(const char *name, float cx, float cy, float r) {
    int sum = 0;
    for (int k = 0; name[k] != '\0'; k++)
        sum += name[k];
    DrawCircleV((Vector2){cx, cy}, r, AVATAR_COLORS[sum % 6]);
    char letter[2] = {name[0], '\0'};
    if (letter[0] >= 'a' && letter[0] <= 'z')
        letter[0] = letter[0] - 'a' + 'A';
    if (letter[0] == '\0')
        letter[0] = '?';
    TxtCenter(letter, cx, cy - r * 0.62f, r * 1.25f, WHITE, 1);
}

void StatePill(int state, float x, float y) {
    Color c = StateColor(state);
    DrawRectangleRounded((Rectangle){x, y, 92, 20}, 0.5f, 8, Fade(c, 0.16f));
    DrawCircleV((Vector2){x + 11, y + 10}, 3.5f, c);
    Txt(stateName(state), x + 20, y + 2, 14, c, 1);
}

// adds a value at the end of a history list (the oldest one falls off)
void Push(float list[], int *count, float value) {
    if (*count < HISTORY) {
        list[*count] = value;
        (*count)++;
        return;
    }
    for (int k = 1; k < HISTORY; k++)
        list[k - 1] = list[k];
    list[HISTORY - 1] = value;
}

int VisibleRows() {
    return (int)((TABLE.height - 36) / ROW_H);
}

// =====================================================================
//  Data
// =====================================================================
// "Kill tree" needs to know the size of the tree. We count it only when
// something changes, not 60 times a second.
void CountSelectedTree() {
    int list[MAX_PROCS];
    int i = findProcess(selectedPid);
    selectedTreeSize = (i == -1) ? 0 : collectTree(i, list, 0, 0);
}

void DoRefresh() {
    refreshProcesses();
    sortProcesses(sortBy);
    rowsDirty = 1;

    // CPU of the whole computer: all cores together = 100%
    float total = 0;
    for (int i = 0; i < procCount; i++)
        total += procs[i].cpuPercent;
    total = total / osCpuCount();
    if (total > 100)
        total = 100;
    Push(totalHistory, &totalCount, total);

    if (selectedPid != -1) {
        int i = findProcess(selectedPid);
        if (i == -1) {
            SetStatus(TextFormat("PID %d is gone (it ended).", selectedPid), 0);
            selectedPid = -1;
        } else {
            Push(cpuHistory, &cpuCount, procs[i].cpuPercent);
            CountSelectedTree();
        }
    }
}

void BuildRows() {
    rowCount = 0;
    if (viewTree) {
        buildTree(-1);
        for (int k = 0; k < treeCount; k++) {
            if (matchesSearch(treeOrder[k], searchText)) {
                rows[rowCount] = treeOrder[k];
                rowDepth[rowCount] = treeDepth[k];
                rowCount++;
            }
        }
    } else {
        for (int i = 0; i < procCount; i++) {
            if (matchesSearch(i, searchText)) {
                rows[rowCount] = i;
                rowDepth[rowCount] = 0;
                rowCount++;
            }
        }
    }
    rowsDirty = 0;
    if (firstRow > rowCount - VisibleRows())
        firstRow = rowCount - VisibleRows();
    if (firstRow < 0)
        firstRow = 0;
}

int SelectedRow() {
    for (int r = 0; r < rowCount; r++)
        if (procs[rows[r]].pid == selectedPid)
            return r;
    return -1;
}

// scrolls the table so the selected process can be seen
void ShowSelected() {
    int r = SelectedRow();
    if (r == -1)
        return;
    if (r < firstRow)
        firstRow = r;
    if (r >= firstRow + VisibleRows())
        firstRow = r - VisibleRows() + 1;
}

void Select(int pid) {
    if (pid == selectedPid)
        return;
    selectedPid = pid;
    cpuCount = 0;
    int i = findProcess(pid);
    if (i != -1)
        Push(cpuHistory, &cpuCount, procs[i].cpuPercent);
    CountSelectedTree();
}

// =====================================================================
//  Drawing
// =====================================================================
void Chip(float x, float w, const char *label, const char *value, Color valueColor) {
    DrawRectangleRounded((Rectangle){x, 12, w, 50}, 0.25f, 8, C_PANEL);
    Txt(label, x + 12, 18, 11, C_MUTED, 1);
    Txt(value, x + 12, 32, 22, valueColor, 1);
}

void DrawGraph(float history[], int count, Rectangle r, Color c, float minTop) {
    DrawRectangleRounded(r, 0.12f, 8, C_BG);
    float top = minTop;
    for (int k = 0; k < count; k++)
        if (history[k] > top)
            top = history[k];
    for (int g = 1; g < 4; g++) {
        float gy = r.y + r.height * g / 4;
        DrawLineEx((Vector2){r.x + 4, gy}, (Vector2){r.x + r.width - 4, gy}, 1, Fade(C_LINE, 0.6f));
    }
    float step = (r.width - 8) / (HISTORY - 1);
    // newest value on the right
    for (int k = 0; k < count; k++) {
        float x = r.x + 4 + (HISTORY - count + k) * step;
        float h = (r.height - 8) * history[k] / top;
        DrawRectangle((int)x, (int)(r.y + r.height - 4 - h), (int)step + 1, (int)h, Fade(c, 0.22f));
        if (k > 0) {
            float px = x - step;
            float ph = (r.height - 8) * history[k - 1] / top;
            DrawLineEx((Vector2){px, r.y + r.height - 4 - ph}, (Vector2){x, r.y + r.height - 4 - h}, 2, c);
        }
    }
}

void DrawHeader() {
    // logo: three CPU bars
    DrawRectangleRounded((Rectangle){16, 14, 46, 46}, 0.3f, 8, Fade(C_ACCENT, 0.15f));
    for (int k = 0; k < 3; k++) {
        float h = 10 + 18 * (0.5f + 0.5f * sinf(animTime * 2 + k * 1.3f));
        DrawRectangleRounded((Rectangle){25 + k * 10, 52 - h, 7, h}, 0.4f, 4, C_ACCENT);
    }
    Txt("Simple Task Manager", 74, 13, 27, C_TEXT, 1);
    Txt(TextFormat("Operating Systems project  -  %s  -  this program is PID %d", osName(), osMyPid()),
        74, 44, 14, C_MUTED, 0);

    int running = 0, suspended = 0, threads = 0;
    for (int i = 0; i < procCount; i++) {
        if (procs[i].state == STATE_RUNNING) running++;
        if (procs[i].state == STATE_SUSPENDED) suspended++;
        if (procs[i].threads > 0) threads += procs[i].threads;
    }
    float total = totalCount > 0 ? totalHistory[totalCount - 1] : 0;

    Chip(574, 106, "PROCESSES", TextFormat("%d", procCount), C_TEXT);
    Chip(688, 106, "THREADS", TextFormat("%d", threads), C_TEXT);
    Chip(802, 98, "RUNNING", TextFormat("%d", running), C_GOOD);
    Chip(908, 106, "SUSPENDED", TextFormat("%d", suspended), suspended > 0 ? C_WARN : C_TEXT);
    Chip(1022, 242, "TOTAL CPU", TextFormat("%.0f%%", total), CpuColor(total));
    DrawGraph(totalHistory, totalCount, (Rectangle){1110, 18, 146, 38}, C_ACCENT, 100);
}

void DrawToolbar() {
    // search box (every key you type goes here)
    Rectangle box = {16, 76, 330, 36};
    DrawRectangleRounded(box, 0.3f, 8, C_PANEL);
    DrawRectangleRoundedLinesEx(box, 0.3f, 8, 1.5f, searchText[0] ? C_ACCENT : C_LINE);
    DrawCircleLinesV((Vector2){36, 92}, 7, C_MUTED);
    DrawLineEx((Vector2){41, 97}, (Vector2){46, 102}, 2, C_MUTED);
    if (searchText[0] == '\0') {
        Txt("Search by name or PID (just type)", 56, 85, 16, C_DIM, 0);
    } else {
        Txt(searchText, 56, 85, 16, C_TEXT, 0);
        if (fmodf(animTime, 1.0f) < 0.6f) {
            float cx = 57 + TxtW(searchText, 16, 0);
            DrawLineEx((Vector2){cx, 84}, (Vector2){cx, 104}, 1.5f, C_ACCENT);
        }
        if (Button((Rectangle){318, 83, 22, 22}, "x", C_PANEL2, C_MUTED, 0)) {
            searchText[0] = '\0';
            rowsDirty = 1;
        }
    }

    // List / Tree tabs
    const char *tabs[2] = {"List", "Tree"};
    for (int t = 0; t < 2; t++) {
        Rectangle r = {358 + t * 82, 76, 78, 36};
        int on = (viewTree == t);
        DrawRectangleRounded(r, 0.3f, 8, on ? Fade(C_ACCENT, 0.2f) : (Hover(r) ? C_PANEL2 : C_PANEL));
        TxtCenter(tabs[t], r.x + r.width / 2, r.y + 9, 17, on ? C_ACCENT : C_MUTED, 1);
        if (Clicked(r) && !on) {
            viewTree = t;
            rowsDirty = 1;
            firstRow = 0;
            scrollToSelected = 1;
        }
    }

    // live / paused
    Rectangle live = {532, 76, 112, 36};
    DrawRectangleRounded(live, 0.3f, 8, Hover(live) ? C_PANEL2 : C_PANEL);
    if (paused) {
        DrawRectangle(548, 87, 4, 14, C_WARN);
        DrawRectangle(556, 87, 4, 14, C_WARN);
        Txt("Paused", 570, 85, 17, C_WARN, 1);
    } else {
        float a = 0.5f + 0.5f * sinf(animTime * 5);
        DrawCircleV((Vector2){554, 94}, 9, Fade(C_GOOD, 0.25f * a));
        DrawCircleV((Vector2){554, 94}, 5, C_GOOD);
        Txt("Live", 570, 85, 17, C_GOOD, 1);
    }
    if (Clicked(live)) {
        paused = !paused;
        SetStatus(paused ? "Paused: the list stops updating." : "Live: the list updates every second.", 0);
    }

    TxtRight(TextFormat("showing %d of %d", rowCount, procCount), TABLE.x + TABLE.width, 86, 15, C_MUTED, 0);
}

void DrawTable() {
    DrawRectangleRounded(TABLE, 0.02f, 8, C_PANEL);

    // column titles (click one to sort, only in the list view)
    float hy = TABLE.y + 10;
    const char *titles[6] = {"PID", "NAME", "STATE", "CPU", "MEMORY", "THREADS"};
    float xs[6] = {COL_PID, COL_NAME, COL_STATE, COL_CPU, COL_MEM_RIGHT, COL_THREADS_RIGHT};
    int sorts[6] = {SORT_PID, SORT_NAME, -1, SORT_CPU, SORT_MEMORY, -1};
    for (int c = 0; c < 6; c++) {
        int right = (c >= 4);
        const char *t = titles[c];
        if (c == 1 && viewTree)
            t = "NAME (parent > children)";
        float w = TxtW(t, 13, 1);
        float x = right ? xs[c] - w : xs[c];
        Rectangle hit = {x - 4, hy - 4, w + 20, 22};
        int on = (!viewTree && sorts[c] == sortBy);
        Color col = on ? C_ACCENT : C_MUTED;
        if (!viewTree && sorts[c] != -1 && Hover(hit))
            col = C_TEXT;
        Txt(t, x, hy, 13, col, 1);
        if (on)
            Tri((Vector2){x + w + 5, hy + 5}, (Vector2){x + w + 13, hy + 5}, (Vector2){x + w + 9, hy + 10}, C_ACCENT);
        if (!viewTree && sorts[c] != -1 && Clicked(hit) && sortBy != sorts[c]) {
            sortBy = sorts[c];
            sortProcesses(sortBy);
            rowsDirty = 1;
            scrollToSelected = 1;
        }
    }
    DrawLineEx((Vector2){TABLE.x, TABLE.y + 34}, (Vector2){TABLE.x + TABLE.width, TABLE.y + 34}, 1, C_LINE);

    if (rowCount == 0) {
        TxtCenter(TextFormat("No process matches \"%s\"", searchText), TABLE.x + TABLE.width / 2, TABLE.y + 120, 18, C_MUTED, 0);
        return;
    }

    float dt = GetFrameTime();
    int visible = VisibleRows();
    for (int r = 0; r < visible && firstRow + r < rowCount; r++) {
        int i = rows[firstRow + r];
        struct Process *p = &procs[i];
        float y = TABLE.y + 36 + r * ROW_H;
        Rectangle rr = {TABLE.x + 4, y, TABLE.width - 22, ROW_H};
        int selected = (p->pid == selectedPid);

        if (selected) {
            DrawRectangleRounded(rr, 0.25f, 6, Fade(C_ACCENT, 0.16f));
            DrawRectangle((int)rr.x, (int)y + 4, 3, ROW_H - 8, C_ACCENT);
        } else if (Hover(rr)) {
            DrawRectangleRounded(rr, 0.25f, 6, C_PANEL2);
        } else if ((firstRow + r) % 2 == 1) {
            DrawRectangle((int)rr.x, (int)y, (int)rr.width, ROW_H, C_ZEBRA);
        }
        if (p->isNew)       // just appeared: green glow
            DrawRectangleRounded(rr, 0.25f, 6, Fade(C_GOOD, 0.18f));
        if (Clicked(rr))
            Select(p->pid);

        float ty = y + 6;
        Txt(TextFormat("%d", p->pid), COL_PID, ty, 15, C_MUTED, 0);

        // name, moved right by its depth in the tree view
        int depth = rowDepth[firstRow + r];
        if (depth > 12)
            depth = 12;
        float nx = COL_NAME + depth * 16;
        if (depth > 0) {
            float lx = nx - 9;
            DrawLineEx((Vector2){lx, y}, (Vector2){lx, y + ROW_H / 2}, 1, C_DIM);
            DrawLineEx((Vector2){lx, y + ROW_H / 2}, (Vector2){nx - 1, y + ROW_H / 2}, 1, C_DIM);
        }
        Avatar(p->name, nx + 10, y + ROW_H / 2, 9);
        float maxW = COL_STATE - 16 - (nx + 26);
        int orphan = (viewTree && depth == 0 && p->ppid > 0 && p->parent == -1);
        if (orphan)
            maxW -= 58;
        const char *shown = Fit(p->name, 15, selected, maxW);
        Txt(shown, nx + 26, ty, 15, C_TEXT, selected);
        if (orphan) {
            float ox = nx + 32 + TxtW(shown, 15, selected);
            DrawRectangleRounded((Rectangle){ox, y + 6, 52, 16}, 0.5f, 6, Fade(C_WARN, 0.15f));
            Txt("orphan", ox + 6, y + 7, 12, C_WARN, 1);
        }

        StatePill(p->state, COL_STATE, y + 4);

        // CPU bar (moves smoothly to the new value)
        float *bar = &barValue[p->pid & 65535];
        *bar += (p->cpuPercent - *bar) * fminf(1.0f, dt * 6);
        float shown100 = fminf(*bar, 100);
        DrawRectangleRounded((Rectangle){COL_CPU, y + 11, 74, 7}, 1, 6, C_PANEL2);
        if (shown100 > 0.5f)
            DrawRectangleRounded((Rectangle){COL_CPU, y + 11, 74 * shown100 / 100, 7}, 1, 6, CpuColor(*bar));
        Txt(TextFormat("%.1f%%", p->cpuPercent), COL_CPU + 84, ty, 15, p->cpuPercent >= 1 ? C_TEXT : C_DIM, 0);

        char mem[32];
        formatMemory(p->memory, mem);
        TxtRight(mem, COL_MEM_RIGHT, ty, 15, p->memory >= 0 ? C_TEXT : C_DIM, 0);
        if (p->threads >= 0)
            TxtRight(TextFormat("%d", p->threads), COL_THREADS_RIGHT, ty, 15, C_TEXT, 0);
        else
            TxtRight("-", COL_THREADS_RIGHT, ty, 15, C_DIM, 0);
    }

    // scrollbar
    if (rowCount > visible) {
        Rectangle track = {TABLE.x + TABLE.width - 13, TABLE.y + 40, 6, TABLE.height - 48};
        float thumbH = fmaxf(30, track.height * visible / rowCount);
        float thumbY = track.y + (track.height - thumbH) * firstRow / (rowCount - visible);
        DrawRectangleRounded(track, 1, 6, C_BG);
        DrawRectangleRounded((Rectangle){track.x, thumbY, 6, thumbH}, 1, 6, draggingScroll ? C_ACCENT : C_DIM);
        Rectangle hit = {track.x - 6, track.y, 18, track.height};
        if (Clicked(hit))
            draggingScroll = 1;
        if (draggingScroll) {
            float t = (GetMousePosition().y - track.y - thumbH / 2) / (track.height - thumbH);
            if (t < 0) t = 0;
            if (t > 1) t = 1;
            firstRow = (int)(t * (rowCount - visible) + 0.5f);
        }
    }
}

// The 5-state diagram, the current state lights up
void DrawStateDiagram(int state, float bx, float by) {
    const char *names[5] = {"new", "ready", "running", "waiting", "terminated"};
    float cx[5] = {46, 86, 258, 172, 298};
    float cy[5] = {20, 76, 76, 128, 20};

    int lit = 0;
    if (state == STATE_RUNNING) lit = 2;
    if (state == STATE_WAITING || state == STATE_SUSPENDED) lit = 3;
    if (state == STATE_ZOMBIE) lit = 4;
    Color litColor = StateColor(state);

    // arrows first, so the boxes are drawn on top of them
    Color a = C_DIM;
    Arrow(bx + 56, by + 32, bx + 74, by + 63, a);     // new -> ready
    Arrow(bx + 128, by + 71, bx + 215, by + 71, a);   // ready -> running
    Arrow(bx + 215, by + 82, bx + 128, by + 82, a);   // running -> ready
    Arrow(bx + 266, by + 63, bx + 288, by + 33, a);   // running -> terminated
    Arrow(bx + 246, by + 89, bx + 214, by + 118, a);  // running -> waiting
    Arrow(bx + 130, by + 118, bx + 98, by + 89, a);   // waiting -> ready
    Txt("admitted", bx + 2, by + 40, 11, C_DIM, 0);
    TxtCenter("dispatch", bx + 172, by + 56, 11, C_DIM, 0);
    TxtCenter("interrupt", bx + 172, by + 85, 11, C_DIM, 0);
    Txt("exit", bx + 284, by + 46, 11, C_DIM, 0);
    Txt("I/O wait", bx + 238, by + 112, 11, C_DIM, 0);
    TxtRight("I/O done", bx + 106, by + 112, 11, C_DIM, 0);

    for (int k = 0; k < 5; k++) {
        Rectangle r = {bx + cx[k] - 42, by + cy[k] - 12, 84, 24};
        if (k == lit) {
            float glow = 2 + 2 * sinf(animTime * 4);
            DrawRectangleRounded((Rectangle){r.x - glow, r.y - glow, r.width + 2 * glow, r.height + 2 * glow},
                                 0.6f, 8, Fade(litColor, 0.25f));
            DrawRectangleRounded(r, 0.6f, 8, litColor);
            TxtCenter(names[k], r.x + 42, r.y + 4, 14, C_BG, 1);
        } else {
            DrawRectangleRounded(r, 0.6f, 8, C_PANEL2);
            DrawRectangleRoundedLinesEx(r, 0.6f, 8, 1, C_LINE);
            TxtCenter(names[k], r.x + 42, r.y + 4, 14, C_MUTED, 0);
        }
    }

    const char *note = "Running = on the CPU, or ready and waiting for it";
    if (state == STATE_RUNNING && strcmp(osName(), "Windows") == 0)
        note = "Windows doesn't say if it is running or waiting";
    if (state == STATE_WAITING) note = "Waiting = sleeping until an event or I/O happens";
    if (state == STATE_SUSPENDED) note = "Suspended by a user: waits until someone resumes it";
    if (state == STATE_ZOMBIE) note = "Zombie: finished, but its parent did not call wait()";
    if (state == STATE_NEW) note = "New: the OS is still creating it";
    Txt(note, bx, by + 148, 13, litColor, 0);
}

void InfoRow(const char *label, const char *value, float x, float y, float w, Color c) {
    Txt(label, x, y, 15, C_MUTED, 0);
    TxtRight(Fit(value, 15, 1, w - 120), x + w, y, 15, c, 1);
}

void DrawEmptyPanel(float x, float y, float w) {
    Txt("PROCESS CONTROL BLOCK", x, y, 12, C_MUTED, 1);
    Txt("Select a process", x, y + 24, 24, C_TEXT, 1);
    Txt("The OS keeps a PCB for every process:", x, y + 66, 15, C_MUTED, 0);
    Txt("its ID, state, parent, priority, CPU", x, y + 86, 15, C_MUTED, 0);
    Txt("time and memory. Click a row to open it.", x, y + 106, 15, C_MUTED, 0);

    Txt("PROCESS STATES", x, y + 150, 12, C_MUTED, 1);
    int states[5] = {STATE_RUNNING, STATE_WAITING, STATE_SUSPENDED, STATE_ZOMBIE, STATE_NEW};
    const char *meaning[5] = {"on the CPU or ready for it", "sleeping until an event / I/O",
                              "paused by a user", "ended, parent didn't wait()", "being created"};
    for (int k = 0; k < 5; k++) {
        StatePill(states[k], x, y + 174 + k * 30);
        Txt(meaning[k], x + 104, y + 176 + k * 30, 14, C_MUTED, 0);
    }

    Txt("WHOLE COMPUTER CPU (ALL CORES)", x, y + 340, 12, C_MUTED, 1);
    DrawGraph(totalHistory, totalCount, (Rectangle){x, y + 360, w, 120}, C_ACCENT, 100);
    Txt(TextFormat("%d CPU cores  -  100%% in the table = one full core", osCpuCount()), x, y + 490, 13, C_DIM, 0);
}

void DrawPanel() {
    DrawRectangleRounded(PANEL, 0.02f, 8, C_PANEL);
    float x = PANEL.x + 18, y = PANEL.y + 16, w = PANEL.width - 36;

    int i = (selectedPid == -1) ? -1 : findProcess(selectedPid);
    if (i == -1) {
        DrawEmptyPanel(x, y, w);
        return;
    }
    struct Process *p = &procs[i];
    char text[64];

    Txt("PROCESS CONTROL BLOCK", x, y, 12, C_MUTED, 1);
    Avatar(p->name, x + 20, y + 42, 20);
    Txt(Fit(p->name, 22, 1, w - 52), x + 50, y + 22, 22, C_TEXT, 1);
    Txt(TextFormat("PID %d", p->pid), x + 50, y + 48, 15, C_ACCENT, 1);
    StatePill(p->state, x + w - 92, y + 48);
    y += 80;

    // parent (click it to jump to the parent)
    Txt("Parent", x, y, 15, C_MUTED, 0);
    if (p->parent != -1) {
        const char *ptext = Fit(TextFormat("%s (%d)", procs[p->parent].name, p->ppid), 15, 1, w - 120);
        Rectangle link = {x + w - TxtW(ptext, 15, 1), y, TxtW(ptext, 15, 1), 18};
        TxtRight(ptext, x + w, y, 15, Hover(link) ? C_TEXT : C_ACCENT, 1);
        DrawLineEx((Vector2){link.x, y + 18}, (Vector2){x + w, y + 18}, 1, Fade(C_ACCENT, 0.5f));
        if (Clicked(link)) {
            pendingAction = ACT_SELECT;
            pendingPid = p->ppid;
        }
    } else if (p->ppid > 0) {
        TxtRight(TextFormat("orphan (parent %d is gone)", p->ppid), x + w, y, 15, C_WARN, 1);
    } else {
        TxtRight("none (first process)", x + w, y, 15, C_TEXT, 1);
    }
    y += 24;
    InfoRow("Children", TextFormat("%d", countChildren(i)), x, y, w, C_TEXT);
    y += 24;
    InfoRow("Priority", TextFormat("%d", p->priority), x, y, w, C_TEXT);
    y += 24;
    InfoRow("Threads", p->threads >= 0 ? TextFormat("%d", p->threads) : "- (no access)", x, y, w,
            p->threads >= 0 ? C_TEXT : C_DIM);
    y += 24;
    if (p->cpuTime >= 0) {
        formatDuration(p->cpuTime / 1000, text);
        InfoRow("CPU time used", TextFormat("%s  (%.1f s)", text, p->cpuTime / 1000.0), x, y, w, C_TEXT);
    } else {
        InfoRow("CPU time used", "- (no access)", x, y, w, C_DIM);
    }
    y += 24;
    formatMemory(p->memory, text);
    InfoRow("Memory (RAM)", p->memory >= 0 ? text : "- (no access)", x, y, w, p->memory >= 0 ? C_TEXT : C_DIM);
    y += 24;
    if (p->startTime > 0) {
        time_t start = (time_t)p->startTime;
        struct tm *t = localtime(&start);
        formatDuration((long long)time(NULL) - p->startTime, text);
        InfoRow("Started", TextFormat("%02d:%02d:%02d  (%s ago)", t->tm_hour, t->tm_min, t->tm_sec, text), x, y, w, C_TEXT);
    } else {
        InfoRow("Started", "- (no access)", x, y, w, C_DIM);
    }
    y += 22;
    Txt(TextFormat("Priority = %s", osPriorityNote()), x, y, 12, C_DIM, 0);
    y += 26;

    Txt("STATE", x, y, 12, C_MUTED, 1);
    DrawStateDiagram(p->state, x, y + 26);
    y += 196;

    Txt("CPU USAGE (LAST 60 SECONDS)", x, y, 12, C_MUTED, 1);
    TxtRight(TextFormat("%.1f%%", p->cpuPercent), x + w, y - 4, 18, CpuColor(p->cpuPercent), 1);
    DrawGraph(cpuHistory, cpuCount, (Rectangle){x, y + 20, w, 70}, CpuColor(p->cpuPercent), 100);

    // buttons
    int locked = isProtected(p->pid);
    float by = PANEL.y + PANEL.height - 54;
    float bw = (w - 16) / 3;
    if (p->state == STATE_SUSPENDED) {
        if (Button((Rectangle){x, by, bw, 40}, "Resume", C_GOOD, C_BG, locked)) {
            pendingAction = ACT_RESUME;
            pendingPid = p->pid;
        }
    } else {
        if (Button((Rectangle){x, by, bw, 40}, "Suspend", C_WARN, C_BG, locked || p->state == STATE_ZOMBIE)) {
            pendingAction = ACT_SUSPEND;
            pendingPid = p->pid;
        }
    }
    if (Button((Rectangle){x + bw + 8, by, bw, 40}, "Terminate", C_BAD, WHITE, locked)) {
        pendingAction = ACT_ASK_TERMINATE;
        pendingPid = p->pid;
    }
    if (Button((Rectangle){x + 2 * (bw + 8), by, bw, 40}, selectedTreeSize > 99 ? "Kill tree (99+)" : TextFormat("Kill tree (%d)", selectedTreeSize),
               (Color){153, 27, 27, 255}, WHITE, locked)) {
        pendingAction = ACT_ASK_KILLTREE;
        pendingPid = p->pid;
    }
    if (locked)
        TxtCenter("Protected: system process, this program or its terminal", PANEL.x + PANEL.width / 2, by - 20, 12, C_DIM, 0);
}

void DrawStatusBar() {
    Color c = C_MUTED;
    if (statusTimer > 0)
        c = statusError ? C_BAD : C_GOOD;
    DrawCircleV((Vector2){24, 781}, 4, c);
    Txt(statusText, 36, 772, 15, c, 0);
    TxtRight("Wheel: scroll   Up/Down: select   Del: terminate   Esc: clear", VW - 16, 772, 14, C_DIM, 0);
}

// action 1 = terminate one process, 2 = kill the whole tree
void OpenConfirm(int action, int pid) {
    int i = findProcess(pid);
    if (i == -1)
        return;
    confirmAction = action;
    confirmPid = pid;
    int list[MAX_PROCS];
    confirmCount = 1;
    list[0] = i;
    if (action == 2)
        confirmCount = collectTree(i, list, 0, 0);
    for (int k = 0; k < confirmCount; k++)
        confirmList[k] = procs[list[k]].pid;
}

void DrawConfirm() {
    if (confirmAction == 0)
        return;
    int i = findProcess(confirmPid);
    if (i == -1) {
        confirmAction = 0;
        return;
    }
    drawingDialog = 1;

    int count = confirmCount;
    int shown = count < 8 ? count : 8;

    DrawRectangle(0, 0, VW, VH, Fade(BLACK, 0.6f));
    float h = 196 + shown * 24 + (count > shown ? 24 : 0);
    Rectangle box = {VW / 2 - 270, VH / 2 - h / 2, 540, h};
    DrawRectangleRounded(box, 0.06f, 8, C_PANEL);
    DrawRectangleRoundedLinesEx(box, 0.06f, 8, 1.5f, C_BAD);
    float x = box.x + 26, y = box.y + 22;

    if (confirmAction == 1) {
        Txt(Fit(TextFormat("Terminate %s?", procs[i].name), 24, 1, 480), x, y, 24, C_TEXT, 1);
        Txt("It ends right away, anything it did not save is lost.", x, y + 36, 15, C_MUTED, 0);
    } else {
        Txt(Fit(TextFormat("Kill the tree of %s?", procs[i].name), 24, 1, 480), x, y, 24, C_TEXT, 1);
        Txt("Cascading termination: the children die first, then the parent.", x, y + 36, 15, C_MUTED, 0);
    }
    y += 70;
    for (int k = 0; k < shown; k++) {
        int j = findProcess(confirmList[k]);
        const char *name = (j == -1) ? "(already ended)" : procs[j].name;
        Txt(TextFormat("%d.", k + 1), x, y, 15, C_DIM, 0);
        Avatar(name, x + 34, y + 9, 9);
        Txt(Fit(name, 15, 1, 300), x + 50, y, 15, j == -1 ? C_DIM : C_TEXT, 1);
        TxtRight(TextFormat("PID %d", confirmList[k]), box.x + box.width - 26, y, 15, C_MUTED, 0);
        y += 24;
    }
    if (count > shown) {
        Txt(TextFormat("... and %d more", count - shown), x + 50, y, 15, C_MUTED, 0);
        y += 24;
    }

    float by = box.y + box.height - 62;
    if (Button((Rectangle){box.x + box.width - 340, by, 150, 40}, "Cancel", C_PANEL2, C_TEXT, 0)
        || IsKeyPressed(KEY_ESCAPE))
        confirmAction = 0;
    const char *label = confirmAction == 1 ? "Terminate" : TextFormat("Kill %d", count);
    if (Button((Rectangle){box.x + box.width - 176, by, 150, 40}, label, C_BAD, WHITE, 0)
        || IsKeyPressed(KEY_ENTER)) {
        pendingAction = confirmAction == 1 ? ACT_TERMINATE : ACT_KILLTREE;
        pendingPid = confirmPid;
        confirmAction = 0;
    }
    drawingDialog = 0;
}

// =====================================================================
//  Input and actions
// =====================================================================
void HandleKeys() {
    if (confirmAction != 0)
        return;     // the dialog handles Enter and Esc itself

    // typing goes to the search box
    int ch = GetCharPressed();
    while (ch > 0) {
        int n = strlen(searchText);
        if (ch >= 32 && ch < 127 && n < 30) {
            searchText[n] = (char)ch;
            searchText[n + 1] = '\0';
            rowsDirty = 1;
            firstRow = 0;
        }
        ch = GetCharPressed();
    }
    if ((IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) && searchText[0] != '\0') {
        searchText[strlen(searchText) - 1] = '\0';
        rowsDirty = 1;
    }
    if (IsKeyPressed(KEY_ESCAPE)) {
        if (searchText[0] != '\0') {
            searchText[0] = '\0';
            rowsDirty = 1;
        } else {
            selectedPid = -1;
        }
    }

    // Up / Down move the selection
    int move = 0;
    if (IsKeyPressed(KEY_DOWN) || IsKeyPressedRepeat(KEY_DOWN)) move = 1;
    if (IsKeyPressed(KEY_UP) || IsKeyPressedRepeat(KEY_UP)) move = -1;
    if (move != 0 && rowCount > 0) {
        int r = SelectedRow() + move;
        if (SelectedRow() == -1)
            r = firstRow;
        if (r < 0) r = 0;
        if (r >= rowCount) r = rowCount - 1;
        Select(procs[rows[r]].pid);
        ShowSelected();
    }

    if (IsKeyPressed(KEY_DELETE) && selectedPid != -1 && !isProtected(selectedPid))
        OpenConfirm(1, selectedPid);

    // mouse wheel scrolls the table
    float wheel = GetMouseWheelMove();
    if (wheel != 0 && CheckCollisionPointRec(GetMousePosition(), TABLE)) {
        firstRow -= (int)(wheel * 3);
        if (firstRow > rowCount - VisibleRows()) firstRow = rowCount - VisibleRows();
        if (firstRow < 0) firstRow = 0;
    }
    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT))
        draggingScroll = 0;
}

void DoPendingActions() {
    char message[256];
    int ok = 1;
    int action = pendingAction;
    pendingAction = 0;
    if (action == 0)
        return;

    if (action == ACT_SELECT) {
        Select(pendingPid);
        ShowSelected();
        return;
    }
    if (action == ACT_ASK_TERMINATE || action == ACT_ASK_KILLTREE) {
        OpenConfirm(action == ACT_ASK_TERMINATE ? 1 : 2, pendingPid);
        return;
    }
    if (action == ACT_SUSPEND) ok = suspendProcess(pendingPid, message);
    if (action == ACT_RESUME) ok = resumeProcess(pendingPid, message);
    if (action == ACT_TERMINATE) ok = terminateProcess(pendingPid, message);
    if (action == ACT_KILLTREE) ok = killTree(pendingPid, message);
    SetStatus(message, !ok);
    refreshTimer = 0.2f;    // refresh soon so the change shows in the list
}

void Update(float dt) {
    animTime += dt;
    if (statusTimer > 0)
        statusTimer -= dt;
    if (!paused) {
        refreshTimer -= dt;
        if (refreshTimer <= 0) {
            DoRefresh();
            refreshTimer = 1.0f;
        }
    }
    if (rowsDirty) {
        BuildRows();
        if (scrollToSelected) {     // after a tab or sort change
            ShowSelected();
            scrollToSelected = 0;
        }
    }
}

int main() {
    unsigned int flags = FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT;
#ifdef __APPLE__
    flags = flags | FLAG_WINDOW_HIGHDPI;     // sharp text on Retina screens
#endif
    SetConfigFlags(flags);
    SetTraceLogLevel(LOG_WARNING);
    InitWindow(VW, VH, "Simple Task Manager");
    SetExitKey(KEY_NULL);           // Esc clears the search, it does not close the app
    SetTargetFPS(60);

    // make the window fit smaller laptop screens
    int mon = GetCurrentMonitor();
    float fit = fminf(1.0f, fminf(GetMonitorWidth(mon) * 0.92f / VW, GetMonitorHeight(mon) * 0.86f / VH));
    if (fit < 1) {
        SetWindowSize((int)(VW * fit), (int)(VH * fit));
        SetWindowPosition((GetMonitorWidth(mon) - (int)(VW * fit)) / 2, (GetMonitorHeight(mon) - (int)(VH * fit)) / 2);
    }

    // Windows fonts first, then Mac fonts, then the raylib font
    const char *regular[2] = {"C:/Windows/Fonts/segoeui.ttf", "/System/Library/Fonts/Supplemental/Arial.ttf"};
    const char *bold[2] = {"C:/Windows/Fonts/segoeuib.ttf", "/System/Library/Fonts/Supplemental/Arial Bold.ttf"};
    fontR = GetFontDefault();
    fontB = GetFontDefault();
    for (int k = 1; k >= 0; k--) {
        if (FileExists(regular[k])) fontR = LoadFontEx(regular[k], 64, 0, 0);
        if (FileExists(bold[k])) fontB = LoadFontEx(bold[k], 64, 0, 0);
    }
    SetTextureFilter(fontR.texture, TEXTURE_FILTER_BILINEAR);
    SetTextureFilter(fontB.texture, TEXTURE_FILTER_BILINEAR);

    RenderTexture2D canvas = LoadRenderTexture(VW * SUPERSAMPLE, VH * SUPERSAMPLE);
    SetTextureFilter(canvas.texture, TEXTURE_FILTER_BILINEAR);
    Camera2D cam = {{0, 0}, {0, 0}, 0, (float)SUPERSAMPLE};

    DoRefresh();

    while (!WindowShouldClose()) {
        // map the mouse from the real window to the virtual 1280 x 800 screen
        float scale = fminf((float)GetScreenWidth() / VW, (float)GetScreenHeight() / VH);
        float offX = (GetScreenWidth() - VW * scale) / 2;
        float offY = (GetScreenHeight() - VH * scale) / 2;
        SetMouseOffset((int)-offX, (int)-offY);
        SetMouseScale(1 / scale, 1 / scale);

        Update(GetFrameTime());
        HandleKeys();

        BeginTextureMode(canvas);
        BeginMode2D(cam);
        ClearBackground(C_BG);
        DrawHeader();
        DrawToolbar();
        DrawTable();
        DrawPanel();
        DrawStatusBar();
        DrawConfirm();
        EndMode2D();
        EndTextureMode();

        BeginDrawing();
        ClearBackground(BLACK);
        Rectangle src = {0, 0, (float)canvas.texture.width, -(float)canvas.texture.height};
        Rectangle dst = {offX, offY, VW * scale, VH * scale};
        DrawTexturePro(canvas.texture, src, dst, (Vector2){0, 0}, 0, WHITE);
        EndDrawing();

        DoPendingActions();
    }

    UnloadRenderTexture(canvas);
    UnloadFont(fontR);
    UnloadFont(fontB);
    CloseWindow();
    return 0;
}
