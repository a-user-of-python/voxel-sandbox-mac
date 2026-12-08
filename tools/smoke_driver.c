/* smoke_driver — interactive smoke test for the Voxel Sandbox app.
 *
 * Launches the REAL app binary (unmodified main loop) under the
 * current X display (xvfb-run in CI), drives it with synthetic X11
 * input via XTest — real OS-level key/button events through the SDL
 * X11 backend, the same path a player's keyboard takes — and asserts
 * on observable responses read from the app's heartbeat file
 * (VXS_HEARTBEAT_FILE, see src/platform/main.c):
 *
 *   1. the frame counter advances past 120 frames (the loop lives,
 *      and every stage — events/sim/render/ui/swap — completes);
 *   2. at first launch the HUD/help are actually VISIBLE: the app's
 *      framebuffer probe finds the HUD panel and crosshair pixels
 *      (this is the assertion that would have caught the v1.0
 *      "invisible UI / dead input" defect before it shipped);
 *   3. Esc dismisses the first-launch help overlay;
 *   4. holding W for 1.5 s moves the player > 1 m (movement reads the
 *      held-key state, so this also proves SDL_GetKeyboardState is
 *      fed by real input);
 *   5. H reopens help, Esc dismisses it again;
 *   6. a mouse click captures the pointer (relative mouse mode).
 *
 * Usage: smoke_driver --app PATH --data DIR --heartbeat PATH
 * Exit status 0 = all assertions passed. On a timeout the last
 * heartbeat line is printed, naming the stage the frame died in.
 */

#define _POSIX_C_SOURCE 200809L

#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/extensions/XTest.h>

#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

/* ------------------------------------------------------------------ */

typedef struct {
    int valid;
    long frame;
    float px, py, pz;
    int help, menu, diag, cap;
    int ui_dark, ui_white;
} State;

static const char *g_hb_path;
static int g_failures;

static int read_state(State *st) {
    FILE *f = fopen(g_hb_path, "r");
    if (!f) return 0;
    char line[512], last[512] = "";
    while (fgets(line, sizeof(line), f))
        if (strstr(line, "stage=swap")) snprintf(last, sizeof(last), "%s", line);
    fclose(f);
    if (!last[0]) return 0;
    State s;
    memset(&s, 0, sizeof(s));
    if (sscanf(last,
               "frame=%ld stage=swap pos=%f,%f,%f help=%d menu=%d "
               "diag=%d cap=%d ui_dark=%d ui_white=%d",
               &s.frame, &s.px, &s.py, &s.pz, &s.help, &s.menu, &s.diag,
               &s.cap, &s.ui_dark, &s.ui_white) != 10)
        return 0;
    s.valid = 1;
    *st = s;
    return 1;
}

static void dump_last_heartbeat_line(void) {
    FILE *f = fopen(g_hb_path, "r");
    if (!f) { fprintf(stderr, "  (no heartbeat file)\n"); return; }
    char line[512], last[512] = "";
    while (fgets(line, sizeof(line), f))
        snprintf(last, sizeof(last), "%s", line);
    fclose(f);
    fprintf(stderr, "  last heartbeat: %s", last[0] ? last : "(empty)\n");
}

/* poll the heartbeat until pred(st) holds or the timeout expires */
typedef int (*Pred)(const State *st, const void *ctx);
static int wait_for(Pred pred, const void *ctx, int timeout_ms,
                    State *out) {
    int waited = 0;
    while (waited <= timeout_ms) {
        State st;
        if (read_state(&st) && pred(&st, ctx)) {
            if (out) *out = st;
            return 1;
        }
        usleep(100 * 1000);
        waited += 100;
    }
    if (out) read_state(out);
    return 0;
}

static int pred_frame_ge(const State *st, const void *ctx) {
    return st->frame >= *(const long *)ctx;
}
static int pred_help_eq(const State *st, const void *ctx) {
    return st->help == *(const int *)ctx;
}
static int pred_cap_eq(const State *st, const void *ctx) {
    return st->cap == *(const int *)ctx;
}

static void report(int ok, const char *name, const char *detail) {
    printf("SMOKE %s %s%s%s\n", ok ? "PASS" : "FAIL", name,
           detail ? " — " : "", detail ? detail : "");
    fflush(stdout);
    if (!ok) {
        g_failures++;
        dump_last_heartbeat_line();
    }
}

/* app liveness: returns 0 while running, else the wait status */
static pid_t g_app_pid;
static int app_exited(void) {
    int status;
    if (waitpid(g_app_pid, &status, WNOHANG) == g_app_pid) return status + 1;
    return 0;
}
static void check_alive(const char *where) {
    int st = app_exited();
    if (st) {
        st -= 1;
        char detail[160];
        if (WIFSIGNALED(st))
            snprintf(detail, sizeof(detail),
                     "app died at %s: killed by signal %d", where,
                     WTERMSIG(st));
        else
            snprintf(detail, sizeof(detail),
                     "app died at %s: exit status %d", where,
                     WEXITSTATUS(st));
        report(0, "app_stays_alive", detail);
    }
}

static int g_x_errors;
static int x_error_handler(Display *d, XErrorEvent *e) {
    (void)d;
    (void)e;
    g_x_errors++;
    return 0;
}

/* first swap line that carries a UI probe (ui_dark >= 0) */
static int first_probe(State *out) {
    FILE *f = fopen(g_hb_path, "r");
    if (!f) return 0;
    char line[512];
    int found = 0;
    while (fgets(line, sizeof(line), f)) {
        State s;
        memset(&s, 0, sizeof(s));
        if (!strstr(line, "stage=swap")) continue;
        if (sscanf(line,
                   "frame=%ld stage=swap pos=%f,%f,%f help=%d menu=%d "
                   "diag=%d cap=%d ui_dark=%d ui_white=%d",
                   &s.frame, &s.px, &s.py, &s.pz, &s.help, &s.menu, &s.diag,
                   &s.cap, &s.ui_dark, &s.ui_white) == 10 &&
            s.ui_dark >= 0) {
            s.valid = 1;
            *out = s;
            found = 1;
            break;
        }
    }
    fclose(f);
    return found;
}

/* ------------------------------------------------------------------ */

static Window find_window(Display *d, Window root, const char *name) {
    Window r, p, *kids;
    unsigned n, i;
    if (!XQueryTree(d, root, &r, &p, &kids, &n)) return 0;
    Window found = 0;
    for (i = 0; i < n && !found; i++) {
        char *nm = NULL;
        if (XFetchName(d, kids[i], &nm) && nm) {
            if (strstr(nm, name)) found = kids[i];
            XFree(nm);
        }
        if (!found) found = find_window(d, kids[i], name);
    }
    if (kids) XFree(kids);
    return found;
}

static void send_key(Display *d, KeySym ks, int down) {
    KeyCode kc = XKeysymToKeycode(d, ks);
    XTestFakeKeyEvent(d, kc, down, CurrentTime);
    XFlush(d);
}
static void tap_key(Display *d, KeySym ks) {
    send_key(d, ks, 1);
    usleep(60 * 1000);
    send_key(d, ks, 0);
}

int main(int argc, char **argv) {
    const char *app = NULL, *data = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--app") == 0 && i + 1 < argc) app = argv[++i];
        else if (strcmp(argv[i], "--data") == 0 && i + 1 < argc)
            data = argv[++i];
        else if (strcmp(argv[i], "--heartbeat") == 0 && i + 1 < argc)
            g_hb_path = argv[++i];
    }
    if (!app || !data || !g_hb_path) {
        fprintf(stderr,
                "usage: smoke_driver --app PATH --data DIR --heartbeat PATH\n");
        return 2;
    }
    remove(g_hb_path);

    pid_t pid = fork();
    if (pid == 0) {
        setenv("VXS_DATA_DIR", data, 1);
        setenv("VXS_HEARTBEAT_FILE", g_hb_path, 1);
        execl(app, app, (char *)NULL);
        _exit(127);
    }
    if (pid < 0) { perror("fork"); return 2; }
    g_app_pid = pid;

    Display *d = XOpenDisplay(NULL);
    XSetErrorHandler(x_error_handler);
    /* deterministic held keys: X autorepeat emits release/press pairs
     * that would make the held-key state flicker during the W hold */
    XAutoRepeatOff(d);
    if (!d) {
        fprintf(stderr, "smoke_driver: cannot open display\n");
        kill(pid, SIGKILL);
        return 2;
    }
    Window root = DefaultRootWindow(d);
    Window win = 0;
    for (int i = 0; i < 150 && !win; i++) {
        win = find_window(d, root, "Voxel Sandbox");
        if (!win) usleep(100 * 1000);
    }
    if (!win) {
        report(0, "window_appears", "app window never appeared");
        kill(pid, SIGKILL);
        waitpid(pid, NULL, 0);
        return 1;
    }
    XSetInputFocus(d, win, RevertToParent, CurrentTime);
    XRaiseWindow(d, win);
    XFlush(d);

    /* 1. the loop lives: frame counter past 120 */
    long target = 120;
    State st;
    int ok = wait_for(pred_frame_ge, &target, 60000, &st);
    report(ok, "frames_advance_past_120",
           ok ? NULL : "frame counter stalled (see last heartbeat stage)");

    /* 2. UI actually visible at first launch (v1.0 regression gate) */
    State probe;
    if (first_probe(&probe)) {
        char detail[128];
        snprintf(detail, sizeof(detail),
                 "ui_dark=%d ui_white=%d at frame %ld (need >5000 / >10)",
                 probe.ui_dark, probe.ui_white, probe.frame);
        report(probe.ui_dark > 5000 && probe.ui_white > 10,
               "ui_visible_at_launch", detail);
    } else {
        report(0, "ui_visible_at_launch", "no UI probe line in heartbeat");
    }

    check_alive("launch");

    /* 3. Esc dismisses the first-launch help */
    int zero = 0, one = 1;
    tap_key(d, XK_Escape);
    ok = wait_for(pred_help_eq, &zero, 3000, &st);
    report(ok, "esc_dismisses_help", ok ? NULL : "help still open after Esc");

    /* 4. holding W moves the player (held-key state path) */
    State before, after;
    read_state(&before);
    send_key(d, XK_w, 1);
    usleep(1500 * 1000);
    send_key(d, XK_w, 0);
    usleep(400 * 1000);
    read_state(&after);
    float dx = after.px - before.px, dz = after.pz - before.pz;
    float dist = sqrtf(dx * dx + dz * dz);
    char detail[128];
    snprintf(detail, sizeof(detail),
             "moved %.2f m horizontally (%.2f,%.2f -> %.2f,%.2f)", dist,
             before.px, before.pz, after.px, after.pz);
    report(dist > 1.0f, "w_key_moves_player", detail);
    check_alive("w_hold");

    /* 5. H reopens help; Esc dismisses it again */
    tap_key(d, XK_h);
    ok = wait_for(pred_help_eq, &one, 3000, &st);
    report(ok, "h_reopens_help", ok ? NULL : "help did not reopen on H");
    check_alive("h_tap");
    tap_key(d, XK_Escape);
    ok = wait_for(pred_help_eq, &zero, 3000, &st);
    report(ok, "esc_dismisses_help_again", ok ? NULL : "help stuck open");
    check_alive("menu_open");

    /* 6. a mouse click captures the pointer (dismiss the pause menu
     * first if the Esc above opened it, so the click lands in-game) */
    if (read_state(&st) && st.menu) {
        tap_key(d, XK_Escape);
        usleep(300 * 1000);
    }
    {
        /* absolute position: sum offsets up the parent chain to root */
        int rx = 0, ry = 0;
        unsigned ww = 0, wh = 0;
        Window wcur = win;
        while (wcur != 0 && wcur != root) {
            XWindowAttributes at;
            XGetWindowAttributes(d, wcur, &at);
            rx += at.x;
            ry += at.y;
            if (wcur == win) { ww = (unsigned)at.width; wh = (unsigned)at.height; }
            Window wr, wp, *wk;
            unsigned nk;
            if (!XQueryTree(d, wcur, &wr, &wp, &wk, &nk)) break;
            if (wk) XFree(wk);
            wcur = wp;
        }
        XTestFakeMotionEvent(d, DefaultScreen(d), rx + (int)ww / 2,
                             ry + (int)wh / 2, CurrentTime);
        XFlush(d);
        usleep(150 * 1000);
        XTestFakeButtonEvent(d, 1, True, CurrentTime);
        XFlush(d);
        usleep(120 * 1000);
        XTestFakeButtonEvent(d, 1, False, CurrentTime);
        XFlush(d);
        ok = wait_for(pred_cap_eq, &one, 3000, &st);
        report(ok, "click_captures_mouse",
               ok ? NULL : "pointer not captured after click");
    }

    kill(pid, SIGTERM);
    for (int i = 0; i < 20; i++) {
        int status;
        if (waitpid(pid, &status, WNOHANG) == pid) break;
        usleep(100 * 1000);
        if (i == 19) kill(pid, SIGKILL);
    }
    waitpid(pid, NULL, 0);
    XCloseDisplay(d);

    printf("SMOKE RESULT: %s (%d failure%s)\n",
           g_failures ? "FAIL" : "PASS", g_failures,
           g_failures == 1 ? "" : "s");
    return g_failures != 0;
}
