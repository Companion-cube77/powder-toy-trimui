/*
 * tptpad - gamepad -> mouse + keyboard layer for The Powder Toy on muOS
 *
 * Loaded with LD_PRELOAD. It wraps SDL_PollEvent / SDL_WaitEvent(Timeout) /
 * SDL_GetModState / SDL_RenderPresent, so The Powder Toy needs NO source patch
 * and keeps using the firmware's own libSDL2 (which carries the GPU driver and
 * the controller mapping). Only SDL 2.0.18-era API is used (device has 2.28.5).
 *
 * Controls: see CONTROLS.md. Summary of the idea:
 *   left stick  = coarse cursor      right stick = fine cursor
 *   A/B/X       = left/right/middle click
 *   L2 = Ctrl, R2 = Shift (real modifier key events, so rectangle/line work)
 *   L2+R2 / Start held = extra layers for every other shortcut in the readme
 *   Start tap   = arcade-style text entry mode for save names, search, etc.
 *
 * Environment (all optional):
 *   TPTPAD_SPEED  coarse stick speed, fraction of window width per second (0.8)
 *   TPTPAD_FINE   fine stick speed, same unit (0.12)
 *   TPTPAD_DEAD   radial deadzone 0..0.5 (0.12)
 *   TPTPAD_DEBUG  1 = log controller info and events to stderr
 *   TPTPAD_NOCURSOR 1 = do not draw the on-screen arrow
 *
 * Licensed GPLv3 to match The Powder Toy.
 */
#define _GNU_SOURCE
#include <SDL2/SDL.h>
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ------------------------------------------------------------------ state */

static int  (*real_poll)(SDL_Event *);
static SDL_Keymod (*real_getmod)(void);
static void (*real_present)(SDL_Renderer *);

static int inited, debug, nocursor;
static float speed_coarse = 0.80f, speed_fine = 0.12f, deadzone = 0.12f;

static SDL_GameController *pad;
static SDL_JoystickID pad_id = -1;

static float cx = -1.f, cy = -1.f;     /* cursor, window pixels */
static int   lastx = -1, lasty = -1;   /* last integer position sent */
static Uint32 mouse_mask;              /* SDL_BUTTON bits currently held */
static double last_t;

static int l2, r2;                     /* trigger states */
static int start_held, start_used, text_mode;
static int viewmode;                   /* 0..9, tracked for D-pad left/right */

static int ctrl_on, shift_on;          /* modifier keys currently "down" */
static int tmp_ctrl, tmp_shift;        /* temporary modifiers from combos */

#define MODC 1
#define MODS 2

enum { ACT_NONE, ACT_KEY, ACT_MOUSE, ACT_REP };
typedef struct {
    int kind;
    SDL_Keycode key;   /* ACT_KEY / ACT_REP (0 => wheel) */
    int mods;          /* temporary MODC|MODS held while the key is down */
    int mb;            /* ACT_MOUSE */
    int wheel;         /* ACT_REP wheel direction when key == 0 */
    double next;       /* ACT_REP next repeat time */
} Active;
static Active act[SDL_CONTROLLER_BUTTON_MAX];

#define LOG(...) do { if (debug) { fprintf(stderr, "[tptpad] " __VA_ARGS__); fputc('\n', stderr); } } while (0)

/* ---------------------------------------------------------------- helpers */

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static SDL_Window *win(void)
{
    SDL_Window *w = SDL_GetWindowFromID(1);
    if (!w) w = SDL_GetKeyboardFocus();
    if (!w) w = SDL_GetMouseFocus();
    return w;
}

static Uint32 winid(void)
{
    SDL_Window *w = win();
    return w ? SDL_GetWindowID(w) : 0;
}

static Uint16 curmods(void)
{
    Uint16 m = 0;
    if (ctrl_on)  m |= KMOD_LCTRL;
    if (shift_on) m |= KMOD_LSHIFT;
    return m;
}

static void push_key(SDL_Keycode k, int down)
{
    SDL_Event e;
    SDL_zero(e);
    e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
    e.key.windowID = winid();
    e.key.state = down ? SDL_PRESSED : SDL_RELEASED;
    e.key.repeat = 0;
    e.key.keysym.sym = k;
    e.key.keysym.scancode = SDL_GetScancodeFromKey(k);
    e.key.keysym.mod = curmods();
    SDL_PushEvent(&e);
}

static void tap_key(SDL_Keycode k)
{
    push_key(k, 1);
    push_key(k, 0);
}

static void push_text(const char *s)
{
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_TEXTINPUT;
    e.text.windowID = winid();
    strncpy(e.text.text, s, sizeof(e.text.text) - 1);
    SDL_PushEvent(&e);
}

static void push_motion(int dx, int dy)
{
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_MOUSEMOTION;
    e.motion.windowID = winid();
    e.motion.which = 0;
    e.motion.state = mouse_mask;
    e.motion.x = lastx;
    e.motion.y = lasty;
    e.motion.xrel = dx;
    e.motion.yrel = dy;
    SDL_PushEvent(&e);
}

static void push_button(int b, int down)
{
    SDL_Event e;
    SDL_zero(e);
    e.type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
    e.button.windowID = winid();
    e.button.which = 0;
    e.button.button = (Uint8)b;
    e.button.state = down ? SDL_PRESSED : SDL_RELEASED;
    e.button.clicks = 1;
    e.button.x = lastx;
    e.button.y = lasty;
    SDL_PushEvent(&e);
}

static void push_wheel(int y)
{
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_MOUSEWHEEL;
    e.wheel.windowID = winid();
    e.wheel.which = 0;
    e.wheel.x = 0;
    e.wheel.y = y;
    e.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
    SDL_PushEvent(&e);
}

/* ------------------------------------------------------------- modifiers */

static void set_mod(int which, int on)
{
    int *f = which ? &shift_on : &ctrl_on;
    if (*f == on) return;
    *f = on;
    push_key(which ? SDLK_LSHIFT : SDLK_LCTRL, on);
}

/* L2 alone = Ctrl, R2 alone = Shift, both = neither (function layer). */
static void apply_mods(void)
{
    int want_c = (l2 && !r2) || tmp_ctrl > 0;
    int want_s = (r2 && !l2) || tmp_shift > 0;
    set_mod(0, want_c);
    set_mod(1, want_s);
}

static void tmp_mods(int mods, int delta)
{
    if (mods & MODC) tmp_ctrl  += delta;
    if (mods & MODS) tmp_shift += delta;
    if (tmp_ctrl < 0) tmp_ctrl = 0;
    if (tmp_shift < 0) tmp_shift = 0;
    apply_mods();
}

/* -------------------------------------------------------------- bindings */

static void bind_key(Active *a, SDL_Keycode k, int mods)
{
    a->kind = ACT_KEY;
    a->key = k;
    a->mods = mods;
    tmp_mods(mods, +1);
    push_key(k, 1);
}

static void bind_mouse(Active *a, int mb)
{
    a->kind = ACT_MOUSE;
    a->mb = mb;
    mouse_mask |= SDL_BUTTON(mb);
    push_button(mb, 1);
}

/* auto-repeating key (key != 0) or wheel notch (key == 0) */
static void bind_rep(Active *a, SDL_Keycode k, int wheel)
{
    a->kind = ACT_REP;
    a->key = k;
    a->wheel = wheel;
    if (k) tap_key(k); else push_wheel(wheel);
    a->next = now_s() + 0.30;
}

static void bind_view(Active *a, int delta)
{
    (void)a;
    viewmode = (viewmode + delta + 10) % 10;
    tap_key((SDL_Keycode)(SDLK_0 + viewmode));
}

static int base_layer(Active *a, int b)
{
    switch (b) {
    case SDL_CONTROLLER_BUTTON_A:             bind_mouse(a, SDL_BUTTON_LEFT);   return 1;
    case SDL_CONTROLLER_BUTTON_B:             bind_mouse(a, SDL_BUTTON_RIGHT);  return 1;
    case SDL_CONTROLLER_BUTTON_X:             bind_mouse(a, SDL_BUTTON_MIDDLE); return 1;
    case SDL_CONTROLLER_BUTTON_Y:             bind_key(a, SDLK_SPACE, 0);       return 1;
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:  bind_rep(a, SDLK_LEFTBRACKET, 0); return 1;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: bind_rep(a, SDLK_RIGHTBRACKET, 0);return 1;
    case SDL_CONTROLLER_BUTTON_DPAD_UP:       bind_key(a, SDLK_TAB, 0);         return 1;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:     bind_key(a, SDLK_f, 0);           return 1;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:     bind_view(a, -1);                 return 1;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:    bind_view(a, +1);                 return 1;
    case SDL_CONTROLLER_BUTTON_BACK:          bind_key(a, SDLK_e, 0);           return 1;
    }
    return 0;
}

/* L2 held (Ctrl is already down): clipboard / undo / deco / edge, ctrl+wheel */
static int ctrl_layer(Active *a, int b)
{
    switch (b) {
    case SDL_CONTROLLER_BUTTON_B:             bind_key(a, SDLK_x, 0); return 1; /* cut   */
    case SDL_CONTROLLER_BUTTON_X:             bind_key(a, SDLK_y, 0); return 1; /* redo  */
    case SDL_CONTROLLER_BUTTON_Y:             bind_key(a, SDLK_z, 0); return 1; /* undo  */
    case SDL_CONTROLLER_BUTTON_DPAD_UP:       bind_key(a, SDLK_v, 0); return 1; /* paste */
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:     bind_key(a, SDLK_c, 0); return 1; /* copy  */
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:     bind_key(a, SDLK_b, 0); return 1; /* decorations on/off */
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:    bind_key(a, SDLK_e, 0); return 1; /* edge modes */
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:  bind_rep(a, 0, -1);     return 1; /* ctrl+wheel */
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: bind_rep(a, 0, +1);     return 1;
    }
    return 0;
}

/* R2 held (Shift is already down): shift+wheel; everything else is base */
static int shift_layer(Active *a, int b)
{
    switch (b) {
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:  bind_rep(a, 0, -1); return 1;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: bind_rep(a, 0, +1); return 1;
    }
    return 0;
}

/* L2+R2 held (no modifiers): view / simulation toggles */
static int fn_layer(Active *a, int b)
{
    switch (b) {
    case SDL_CONTROLLER_BUTTON_A:             bind_key(a, SDLK_z, 0);      return 1; /* zoom (hold) */
    case SDL_CONTROLLER_BUTTON_B:             bind_key(a, SDLK_g, 0);      return 1; /* grid size   */
    case SDL_CONTROLLER_BUTTON_X:             bind_key(a, SDLK_h, 0);      return 1; /* HUD         */
    case SDL_CONTROLLER_BUTTON_Y:             bind_key(a, SDLK_d, 0);      return 1; /* debug       */
    case SDL_CONTROLLER_BUTTON_DPAD_UP:       bind_key(a, SDLK_y, 0);      return 1; /* air mode    */
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:     bind_key(a, SDLK_w, 0);      return 1; /* gravity mode*/
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:     bind_key(a, SDLK_u, 0);      return 1; /* ambient heat*/
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:    bind_key(a, SDLK_n, 0);      return 1; /* newtonian   */
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:  bind_key(a, SDLK_EQUALS, 0); return 1; /* reset air   */
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: bind_key(a, SDLK_i, 0);      return 1; /* invert      */
    case SDL_CONTROLLER_BUTTON_BACK:          bind_key(a, SDLK_EQUALS, MODC); return 1; /* reset electricity */
    }
    return 0;
}

/* Start held: files, stamps, console, paste transforms */
static int start_layer(Active *a, int b)
{
    switch (b) {
    case SDL_CONTROLLER_BUTTON_A:             bind_key(a, SDLK_s, 0);              return 1; /* save stamp  */
    case SDL_CONTROLLER_BUTTON_B:             bind_key(a, SDLK_l, 0);              return 1; /* load stamp  */
    case SDL_CONTROLLER_BUTTON_X:             bind_key(a, SDLK_k, 0);              return 1; /* stamp library */
    case SDL_CONTROLLER_BUTTON_Y:             bind_key(a, SDLK_p, 0);              return 1; /* screenshot  */
    case SDL_CONTROLLER_BUTTON_DPAD_UP:       bind_key(a, SDLK_b, 0);              return 1; /* deco editor */
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:     bind_key(a, SDLK_BACKQUOTE, 0);      return 1; /* console     */
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:     bind_key(a, SDLK_g, MODS);           return 1; /* grid smaller*/
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:    bind_key(a, SDLK_r, 0);              return 1; /* rotate paste*/
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:  bind_key(a, SDLK_r, MODS);           return 1; /* mirror H    */
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: bind_key(a, SDLK_r, MODC | MODS);    return 1; /* mirror V    */
    case SDL_CONTROLLER_BUTTON_BACK:          bind_key(a, SDLK_F11, 0);            return 1; /* fullscreen  */
    }
    return 0;
}

/* ------------------------------------------------------------- text mode */

static const char CHARSET[] = "abcdefghijklmnopqrstuvwxyz0123456789 -_.";
static int ti, tpending, tupper;

static void text_emit(void)
{
    char s[2] = { CHARSET[ti], 0 };
    if (tupper && s[0] >= 'a' && s[0] <= 'z') s[0] = (char)(s[0] - 32);
    push_text(s);
    tpending = 1;
}

static void text_press(int b)
{
    const int n = (int)sizeof(CHARSET) - 1;
    switch (b) {
    case SDL_CONTROLLER_BUTTON_DPAD_UP:
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
        if (tpending) tap_key(SDLK_BACKSPACE);
        ti = (ti + (b == SDL_CONTROLLER_BUTTON_DPAD_UP ? 1 : n - 1)) % n;
        text_emit();
        break;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:   /* commit this character */
        tpending = 0;
        ti = 0;
        break;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:    /* backspace */
        tap_key(SDLK_BACKSPACE);
        tpending = 0;
        break;
    case SDL_CONTROLLER_BUTTON_A:            /* enter / OK */
        tpending = 0;
        tap_key(SDLK_RETURN);
        break;
    case SDL_CONTROLLER_BUTTON_B:            /* cancel */
        tpending = 0;
        tap_key(SDLK_ESCAPE);
        break;
    case SDL_CONTROLLER_BUTTON_X:            /* space */
        tpending = 0;
        push_text(" ");
        break;
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: /* upper/lower case */
        tupper ^= 1;
        if (tpending) { tap_key(SDLK_BACKSPACE); text_emit(); }
        break;
    }
}

/* ------------------------------------------------- press / release logic */

static void press(int b)
{
    Active *a;
    if (b < 0 || b >= SDL_CONTROLLER_BUTTON_MAX) return;
    a = &act[b];
    memset(a, 0, sizeof(*a));

    if (b == SDL_CONTROLLER_BUTTON_START) { start_held = 1; start_used = 0; return; }
    if (b == SDL_CONTROLLER_BUTTON_GUIDE) { bind_key(a, SDLK_ESCAPE, 0); return; }

    if (text_mode) { text_press(b); return; }

    if (start_held) {
        start_used = 1;
        if (start_layer(a, b)) return;
    } else if (l2 && r2) {
        if (fn_layer(a, b)) return;
    } else if (l2) {
        if (ctrl_layer(a, b)) return;
    } else if (r2) {
        if (shift_layer(a, b)) return;
    }
    base_layer(a, b);
}

static void release(int b)
{
    Active *a;
    if (b < 0 || b >= SDL_CONTROLLER_BUTTON_MAX) return;
    a = &act[b];

    if (b == SDL_CONTROLLER_BUTTON_START) {
        start_held = 0;
        if (!start_used) {
            text_mode = !text_mode;
            tpending = 0;
            ti = 0;
            LOG("text mode %s", text_mode ? "on" : "off");
        }
        return;
    }

    switch (a->kind) {
    case ACT_KEY:
        push_key(a->key, 0);
        tmp_mods(a->mods, -1);
        break;
    case ACT_MOUSE:
        mouse_mask &= ~SDL_BUTTON(a->mb);
        push_button(a->mb, 0);
        break;
    default:
        break;
    }
    a->kind = ACT_NONE;
}

static void release_all(void)
{
    int i;
    for (i = 0; i < SDL_CONTROLLER_BUTTON_MAX; i++) release(i);
    l2 = r2 = 0;
    apply_mods();
}

/* ----------------------------------------------------------------- tick */

static void stick(float x, float y, float gamma, float *ox, float *oy)
{
    float m = hypotf(x, y), s, k;
    if (m < deadzone) { *ox = *oy = 0.f; return; }
    s = (m - deadzone) / (1.f - deadzone);
    if (s > 1.f) s = 1.f;
    k = powf(s, gamma) / m;
    *ox = x * k;
    *oy = y * k;
}

static void tick(void)
{
    double t;
    float dt, lx, ly, rx, ry, ax, ay, bx, by;
    int ww, wh, ix, iy, i, v;
    SDL_Window *w;

    if (!pad) return;

    t = now_s();
    dt = (float)(t - last_t);
    last_t = t;
    if (dt > 0.05f || dt < 0.f) dt = 0.05f;

    /* triggers (digital or analog), with hysteresis */
    v = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT);
    if (!l2 && v > 14000) { l2 = 1; apply_mods(); }
    else if (l2 && v < 8000) { l2 = 0; apply_mods(); }
    v = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
    if (!r2 && v > 14000) { r2 = 1; apply_mods(); }
    else if (r2 && v < 8000) { r2 = 0; apply_mods(); }

    /* repeat keys / wheel notches */
    for (i = 0; i < SDL_CONTROLLER_BUTTON_MAX; i++) {
        if (act[i].kind == ACT_REP && t >= act[i].next) {
            if (act[i].key) tap_key(act[i].key); else push_wheel(act[i].wheel);
            act[i].next = t + 0.07;
        }
    }

    w = win();
    if (!w) return;
    SDL_GetWindowSize(w, &ww, &wh);
    if (cx < 0.f) {
        cx = ww / 2.f; cy = wh / 2.f;
        lastx = (int)cx; lasty = (int)cy;
    }

    lx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX)  / 32767.f;
    ly = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY)  / 32767.f;
    rx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX) / 32767.f;
    ry = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY) / 32767.f;
    stick(lx, ly, 2.0f, &ax, &ay);   /* coarse: quadratic, slow near centre */
    stick(rx, ry, 1.5f, &bx, &by);   /* fine: gentler curve                 */

    cx += (ax * speed_coarse + bx * speed_fine) * ww * dt;
    cy += (ay * speed_coarse + by * speed_fine) * ww * dt;
    if (cx < 0.f) cx = 0.f;
    if (cy < 0.f) cy = 0.f;
    if (cx > ww - 1) cx = (float)(ww - 1);
    if (cy > wh - 1) cy = (float)(wh - 1);

    ix = (int)cx;
    iy = (int)cy;
    if (ix != lastx || iy != lasty) {
        int dx = ix - lastx, dy = iy - lasty;
        lastx = ix;
        lasty = iy;
        push_motion(dx, dy);
    }
}

/* --------------------------------------------------------- event filter */

static void open_pad(int index)
{
    SDL_GameController *c;
    if (pad) return;
    c = SDL_GameControllerOpen(index);
    if (!c) { LOG("open failed: %s", SDL_GetError()); return; }
    pad = c;
    pad_id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(c));
    last_t = now_s();
    LOG("using controller '%s'", SDL_GameControllerName(c));
}

/* returns 1 if the event was consumed */
static int handle(SDL_Event *e)
{
    if ((e->type & 0xFF00) != 0x600) return 0; /* joystick/controller range */

    switch (e->type) {
    case SDL_CONTROLLERDEVICEADDED:
        open_pad(e->cdevice.which);
        break;
    case SDL_CONTROLLERDEVICEREMOVED:
        if (pad && e->cdevice.which == pad_id) {
            release_all();
            SDL_GameControllerClose(pad);
            pad = NULL;
            pad_id = -1;
        }
        break;
    case SDL_CONTROLLERBUTTONDOWN:
        LOG("button %d down", e->cbutton.button);
        if (pad && e->cbutton.which == pad_id) press(e->cbutton.button);
        break;
    case SDL_CONTROLLERBUTTONUP:
        if (pad && e->cbutton.which == pad_id) release(e->cbutton.button);
        break;
    case SDL_JOYDEVICEADDED:
        LOG("joystick %d: '%s' gamecontroller=%d", e->jdevice.which,
            SDL_JoystickNameForIndex(e->jdevice.which),
            (int)SDL_IsGameController(e->jdevice.which));
        break;
    default:
        break;
    }
    return 1;
}

static void init(void)
{
    const char *s;
    int i;
    if (inited) return;
    inited = 1;

    real_poll    = (int (*)(SDL_Event *))dlsym(RTLD_NEXT, "SDL_PollEvent");
    real_getmod  = (SDL_Keymod (*)(void))dlsym(RTLD_NEXT, "SDL_GetModState");
    real_present = (void (*)(SDL_Renderer *))dlsym(RTLD_NEXT, "SDL_RenderPresent");

    debug    = (s = getenv("TPTPAD_DEBUG"))    && *s == '1';
    nocursor = (s = getenv("TPTPAD_NOCURSOR")) && *s == '1';
    if ((s = getenv("TPTPAD_SPEED"))) speed_coarse = (float)atof(s);
    if ((s = getenv("TPTPAD_FINE")))  speed_fine   = (float)atof(s);
    if ((s = getenv("TPTPAD_DEAD")))  deadzone     = (float)atof(s);
    if (deadzone < 0.f) deadzone = 0.f;
    if (deadzone > 0.5f) deadzone = 0.5f;

    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER);
    for (i = 0; i < SDL_NumJoysticks(); i++) {
        LOG("joystick %d: '%s' gamecontroller=%d", i, SDL_JoystickNameForIndex(i),
            (int)SDL_IsGameController(i));
        if (SDL_IsGameController(i)) { open_pad(i); break; }
    }
}

/* ----------------------------------------------------------------- hooks */

int SDL_PollEvent(SDL_Event *e)
{
    init();
    for (;;) {
        tick();
        if (!real_poll(e)) return 0;
        if (!handle(e)) return 1;
    }
}

int SDL_WaitEventTimeout(SDL_Event *e, int timeout)
{
    Uint32 end = SDL_GetTicks() + (timeout < 0 ? 0 : (Uint32)timeout);
    for (;;) {
        if (SDL_PollEvent(e)) return 1;
        if (timeout >= 0 && (Sint32)(SDL_GetTicks() - end) >= 0) return 0;
        SDL_Delay(2);
    }
}

int SDL_WaitEvent(SDL_Event *e)
{
    return SDL_WaitEventTimeout(e, -1);
}

SDL_Keymod SDL_GetModState(void)
{
    Uint16 m;
    init();
    m = real_getmod ? (Uint16)real_getmod() : 0;
    return (SDL_Keymod)(m | curmods());
}

/* -------------------------------------------------------- cursor overlay */

static const char *ARROW[] = {
    "X          ",
    "XX         ",
    "X.X        ",
    "X..X       ",
    "X...X      ",
    "X....X     ",
    "X.....X    ",
    "X......X   ",
    "X.......X  ",
    "X........X ",
    "X.....XXXXX",
    "X..X..X    ",
    "X.X X..X   ",
    "XX  X..X   ",
    "X    X..X  ",
    "     X..X  ",
    "      XX   ",
};
#define ARROW_H ((int)(sizeof(ARROW) / sizeof(ARROW[0])))
#define ARROW_W 11

static void draw_overlay(SDL_Renderer *r)
{
    Uint8 or_, og, ob, oa;
    SDL_BlendMode bm;
    float lx0, ly0, lx1, ly1, u, ps;
    int ww, wh, row, col;
    SDL_Window *w = win();

    if (!pad || !w || cx < 0.f) return;

    SDL_GetRenderDrawColor(r, &or_, &og, &ob, &oa);
    SDL_GetRenderDrawBlendMode(r, &bm);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);

    SDL_RenderWindowToLogical(r, lastx, lasty, &lx0, &ly0);
    SDL_RenderWindowToLogical(r, lastx + 1, lasty, &lx1, &ly1);
    u = lx1 - lx0;                 /* logical units per physical pixel */
    if (u <= 0.f) u = 1.f;
    ps = 1.5f * u;                 /* each arrow "pixel" ~1.5 physical px */

    if (!nocursor) {
        for (row = 0; row < ARROW_H; row++) {
            for (col = 0; col < ARROW_W; col++) {
                char c = ARROW[row][col];
                SDL_FRect fr;
                if (c == ' ') continue;
                if (c == 'X') SDL_SetRenderDrawColor(r, 0, 0, 0, 255);
                else          SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
                fr.x = lx0 + col * ps;
                fr.y = ly0 + row * ps;
                fr.w = ps;
                fr.h = ps;
                SDL_RenderFillRectF(r, &fr);
            }
        }
    }

    /* mode dot, top-right: green text, yellow Start layer, cyan L2+R2,
       red Ctrl(L2), orange Shift(R2) */
    {
        int on = 1;
        if (text_mode)            SDL_SetRenderDrawColor(r, 0, 230, 0, 255);
        else if (start_held)      SDL_SetRenderDrawColor(r, 255, 230, 0, 255);
        else if (l2 && r2)        SDL_SetRenderDrawColor(r, 0, 220, 255, 255);
        else if (l2)              SDL_SetRenderDrawColor(r, 255, 40, 40, 255);
        else if (r2)              SDL_SetRenderDrawColor(r, 255, 140, 0, 255);
        else on = 0;
        if (on) {
            SDL_FRect fr;
            SDL_GetWindowSize(w, &ww, &wh);
            SDL_RenderWindowToLogical(r, ww - 18, 6, &lx0, &ly0);
            fr.x = lx0; fr.y = ly0; fr.w = 12.f * u; fr.h = 12.f * u;
            SDL_RenderFillRectF(r, &fr);
        }
    }

    SDL_SetRenderDrawColor(r, or_, og, ob, oa);
    SDL_SetRenderDrawBlendMode(r, bm);
}

void SDL_RenderPresent(SDL_Renderer *r)
{
    init();
    draw_overlay(r);
    if (real_present) real_present(r);
}
