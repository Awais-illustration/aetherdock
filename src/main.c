#define _GNU_SOURCE
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xfixes.h>
#include <X11/extensions/shape.h>
#include <X11/keysym.h>

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "png_loader.h"
#include "shaders.h"

#define MAX_ICONS 20
#define MAX_APPS 512
#define MAX_MENU_ITEMS 9
#define MAX_PARTICLES 64
#define PI_F 3.14159265f

typedef struct {
    float x, y;
    float vx, vy;
    float size;
    float life, max_life;
    float phase;
    float kind; /* 0 = oxygen bubble, 1 = ice glitter speck */
} Particle;

typedef struct {
    char id[96];
    char name[96];
    char icon[160];
    char exec_cmd[256];
    char wm_class[96];
} AppEntry;

typedef struct {
    char key[96];
    char title[96];
    char icon_path[512];
    char exec_cmd[256];
    char wm_class[96];
    int badge;
    int pinned;
    int running;
    int active;
    Window xwin;
    GLuint tex;

    /* Exact Phase 1 spring-damper physics state */
    float scale, scale_v;
    float ox, ox_v;
    float oy, oy_v;
    float sx, sx_v;
    float sy, sy_v;
    float hover, hover_v;
    float squash_wave;
    float drag_x;
    int dragging;
    float appear, appear_v; /* pop-in spring for dynamic running apps */
} DockIcon;

typedef struct {
    int open;
    int icon_idx;
    float x, y, w, h;
    float row_h;
    int hover_row;
    int count;
    const char *labels[MAX_MENU_ITEMS];
    int actions[MAX_MENU_ITEMS];
} ContextMenu;

enum {
    POS_BOTTOM = 0,
    POS_TOP,
    POS_LEFT,
    POS_RIGHT
};

enum {
    ACT_OPEN_FOCUS = 1,
    ACT_PIN_TOGGLE,
    ACT_THEME_CLEAR,
    ACT_THEME_DARK,
    ACT_THEME_AURORA,
    ACT_CYCLE_POS,
    ACT_TOGGLE_BADGES,
    ACT_TOGGLE_AUTOHIDE,
    ACT_RELOAD_ICONS,
    ACT_CLOSE_APP,
    ACT_QUIT_DOCK
};

typedef struct {
    GLuint prog_glass;
    GLuint prog_icon;
    GLuint prog_lens;
    GLuint prog_badge;
    GLuint prog_dot;
    GLuint prog_panel;
    GLuint prog_text;
    GLuint prog_particle;
    GLuint vbo_quad;
    GLuint tex_wall;
    GLuint tex_font;
} RenderState;

static void reload_assets(RenderState *rs, DockIcon *icons, int icon_count);
static int count_pinned(const DockIcon *icons, int icon_count);
static void str_lower_copy(char *dst, size_t n, const char *src);
static GLuint load_texture_from_png_ex(const char *path, int clamp_edge, int mipmap);
static void save_pinned_config(const char *path, DockIcon *icons, int icon_count);

static float frand01(void) {
    return (float)rand() / (float)RAND_MAX;
}

static void spawn_bubble(Particle *ps, float x, float y, float vx_hint) {
    for (int i = 0; i < MAX_PARTICLES; i++) {
        if (ps[i].life <= 0.0f) {
            ps[i].x = x + (frand01() - 0.5f) * 34.0f;
            ps[i].y = y + (frand01() - 0.5f) * 26.0f;
            ps[i].vx = vx_hint * 0.04f + (frand01() - 0.5f) * 26.0f;
            ps[i].vy = -28.0f - frand01() * 52.0f;
            ps[i].kind = (frand01() < 0.62f) ? 0.0f : 1.0f;
            ps[i].size = (ps[i].kind < 0.5f) ? (4.5f + frand01() * 7.5f) : (7.0f + frand01() * 9.0f);
            ps[i].max_life = 0.65f + frand01() * 0.85f;
            ps[i].life = ps[i].max_life;
            ps[i].phase = frand01() * 6.28318f;
            return;
        }
    }
}

static void read_icon_theme(char *out, size_t n) {
    out[0] = '\0';
    FILE *fp = popen("gsettings get org.cinnamon.desktop.interface icon-theme 2>/dev/null", "r");
    if (!fp) return;
    if (fgets(out, (int)n, fp)) {
        out[strcspn(out, "\r\n")] = '\0';
    }
    pclose(fp);
}

static void refresh_theme_icons(RenderState *rs, DockIcon *icons, int icon_count) {
    int rc = system("python3 prepare_assets.py --refresh-icons >/dev/null 2>&1");
    (void)rc;
    reload_assets(rs, icons, icon_count);
}

static void url_decode_inplace(char *s) {
    char *src = s, *dst = s;
    while (*src) {
        if (*src == '%' && isxdigit((unsigned char)src[1]) && isxdigit((unsigned char)src[2])) {
            char hex[3] = { src[1], src[2], '\0' };
            *dst++ = (char)strtol(hex, NULL, 16);
            src += 3;
        } else {
            *dst++ = *src++;
        }
    }
    *dst = '\0';
}

static int pin_dropped_desktop_file(const char *path, DockIcon *icons, int *icon_count) {
    if (!path || !path[0] || *icon_count >= MAX_ICONS) return 0;
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "python3 prepare_assets.py --add-desktop '%s' 2>/dev/null", path);
    FILE *fp = popen(cmd, "r");
    if (!fp) return 0;
    char line[1024];
    int ok = 0;
    if (fgets(line, sizeof(line), fp)) {
        line[strcspn(line, "\r\n")] = '\0';
        char *p1 = strtok(line, "|");
        char *p2 = strtok(NULL, "|");
        char *p3 = strtok(NULL, "|");
        char *p4 = strtok(NULL, "|");
        char *p5 = strtok(NULL, "|");
        if (p1 && p2 && p3 && p4) {
            /* Avoid duplicates */
            int exists = 0;
            for (int i = 0; i < *icon_count; i++) {
                if (strcmp(icons[i].key, p1) == 0) {
                    icons[i].pinned = 1;
                    exists = 1;
                    break;
                }
            }
            if (!exists) {
                int insert_at = count_pinned(icons, *icon_count);
                for (int k = *icon_count; k > insert_at; k--) icons[k] = icons[k - 1];
                DockIcon *ic = &icons[insert_at];
                memset(ic, 0, sizeof(*ic));
                snprintf(ic->key, sizeof(ic->key), "%.95s", p1);
                snprintf(ic->title, sizeof(ic->title), "%.95s", p2);
                snprintf(ic->icon_path, sizeof(ic->icon_path), "%.511s", p3);
                snprintf(ic->exec_cmd, sizeof(ic->exec_cmd), "%.255s", p4);
                if (p5) str_lower_copy(ic->wm_class, sizeof(ic->wm_class), p5);
                ic->pinned = 1;
                ic->scale = 0.25f;
                ic->sx = 1.0f;
                ic->sy = 1.0f;
                ic->appear = 0.0f;
                ic->tex = load_texture_from_png_ex(ic->icon_path, 1, 1);
                (*icon_count)++;
                ok = 1;
            }
            save_pinned_config("assets/pinned.conf", icons, *icon_count);
        }
    }
    pclose(fp);
    return ok;
}

static float now_sec(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (float)ts.tv_sec + (float)ts.tv_nsec * 1e-9f;
}

static float clampf(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static void step_spring(float *x, float *v, float target, float k, float c, float dt) {
    float f = -k * (*x - target) - c * (*v);
    *v += f * dt;
    *x += (*v) * dt;
}

static void str_lower_copy(char *dst, size_t n, const char *src) {
    size_t i = 0;
    if (!src) {
        if (n > 0) dst[0] = '\0';
        return;
    }
    for (; i + 1 < n && src[i]; i++) {
        dst[i] = (char)tolower((unsigned char)src[i]);
    }
    dst[i] = '\0';
}

static void sanitize_key(char *dst, size_t n, const char *src) {
    size_t i = 0;
    for (; i + 1 < n && src[i]; i++) {
        unsigned char c = (unsigned char)src[i];
        dst[i] = (isalnum(c) || c == '-' || c == '_') ? (char)tolower(c) : '_';
    }
    dst[i] = '\0';
}

static int file_exists(const char *path) {
    struct stat st;
    return path && stat(path, &st) == 0;
}

static int ci_contains(const char *hay, const char *needle) {
    if (!hay || !needle || !needle[0]) return 0;
    char h[256], nd[256];
    str_lower_copy(h, sizeof(h), hay);
    str_lower_copy(nd, sizeof(nd), needle);
    return strstr(h, nd) != NULL;
}

static GLuint compile_shader(GLenum type, const char *src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(s, sizeof(log), NULL, log);
        fprintf(stderr, "Shader compile error:\n%s\n", log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static GLuint build_program(const char *vert_src, const char *frag_src) {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, vert_src);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, frag_src);
    if (!vs || !fs) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glBindAttribLocation(p, 0, "a_pos");
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(p, sizeof(log), NULL, log);
        fprintf(stderr, "Program link error:\n%s\n", log);
        glDeleteProgram(p);
        p = 0;
    }
    glDeleteShader(vs);
    glDeleteShader(fs);
    return p;
}

static GLuint upload_texture_rgba_ex(const ImageRGBA *img, int clamp_edge, int mipmap) {
    if (!img || !img->pixels) return 0;
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mipmap ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    GLint wrap = clamp_edge ? GL_CLAMP_TO_EDGE : GL_REPEAT;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img->width, img->height, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, img->pixels);
    if (mipmap) glGenerateMipmap(GL_TEXTURE_2D);
    return tex;
}

static GLuint upload_texture_rgba(const ImageRGBA *img, int clamp_edge) {
    return upload_texture_rgba_ex(img, clamp_edge, 0);
}

static GLuint load_texture_from_png_ex(const char *path, int clamp_edge, int mipmap) {
    ImageRGBA img;
    if (!load_png_rgba(path, &img)) return 0;
    GLuint tex = upload_texture_rgba_ex(&img, clamp_edge, mipmap);
    free_image_rgba(&img);
    return tex;
}

static GLuint load_texture_from_png(const char *path, int clamp_edge) {
    return load_texture_from_png_ex(path, clamp_edge, 0);
}

/* Read the exact highest-resolution app icon embedded in an X11 window (_NET_WM_ICON) */
static GLuint load_texture_from_xwin_icon(Display *dpy, Window w) {
    Atom atom = XInternAtom(dpy, "_NET_WM_ICON", False);
    Atom actual_type;
    int actual_fmt;
    unsigned long nitems, bytes_after;
    unsigned char *prop = NULL;
    if (XGetWindowProperty(dpy, w, atom, 0, 262144, False, XA_CARDINAL,
                           &actual_type, &actual_fmt, &nitems, &bytes_after, &prop) != Success || !prop) {
        return 0;
    }

    unsigned long *data = (unsigned long *)prop;
    unsigned long idx = 0;
    unsigned long best_w = 0, best_h = 0, best_off = 0;
    int found = 0;
    while (idx + 2 < nitems) {
        unsigned long iw = data[idx];
        unsigned long ih = data[idx + 1];
        if (iw == 0 || ih == 0 || iw > 512 || ih > 512) break;
        unsigned long sz = iw * ih;
        if (idx + 2 + sz > nitems) break;
        if (!found || (iw * ih > best_w * best_h)) {
            best_w = iw;
            best_h = ih;
            best_off = idx + 2;
            found = 1;
        }
        idx += 2 + sz;
    }

    GLuint tex = 0;
    if (found && best_w >= 16 && best_h >= 16) {
        size_t count = (size_t)best_w * (size_t)best_h;
        uint8_t *rgba = (uint8_t *)malloc(count * 4);
        if (rgba) {
            for (size_t i = 0; i < count; i++) {
                unsigned long px = data[best_off + i];
                rgba[i * 4 + 0] = (uint8_t)((px >> 16) & 0xFF);
                rgba[i * 4 + 1] = (uint8_t)((px >> 8)  & 0xFF);
                rgba[i * 4 + 2] = (uint8_t)(px & 0xFF);
                rgba[i * 4 + 3] = (uint8_t)((px >> 24) & 0xFF);
            }
            ImageRGBA img = { (int)best_w, (int)best_h, rgba };
            tex = upload_texture_rgba_ex(&img, 1, 1);
            free(rgba);
        }
    }
    XFree(prop);
    return tex;
}

static void create_quad_vbo(RenderState *rs) {
    const float verts[] = {
        0.0f, 0.0f,
        1.0f, 0.0f,
        0.0f, 1.0f,
        1.0f, 1.0f,
    };
    glGenBuffers(1, &rs->vbo_quad);
    glBindBuffer(GL_ARRAY_BUFFER, rs->vbo_quad);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
}

static void draw_quad(RenderState *rs, GLuint prog, float win_w, float win_h,
                      float x, float y, float w, float h) {
    glUseProgram(prog);
    glUniform2f(glGetUniformLocation(prog, "u_win_size"), win_w, win_h);
    glUniform4f(glGetUniformLocation(prog, "u_rect"), x, y, w, h);
    glBindBuffer(GL_ARRAY_BUFFER, rs->vbo_quad);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void *)0);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

static void draw_ui_panel(RenderState *rs, float win_w, float win_h,
                          float x, float y, float w, float h, float radius,
                          float fr, float fg, float fb, float fa,
                          float br, float bg, float bb, float ba, float opacity) {
    glUseProgram(rs->prog_panel);
    glUniform2f(glGetUniformLocation(rs->prog_panel, "u_size"), w, h);
    glUniform1f(glGetUniformLocation(rs->prog_panel, "u_radius"), radius);
    glUniform4f(glGetUniformLocation(rs->prog_panel, "u_fill"), fr, fg, fb, fa);
    glUniform4f(glGetUniformLocation(rs->prog_panel, "u_border"), br, bg, bb, ba);
    glUniform1f(glGetUniformLocation(rs->prog_panel, "u_opacity"), opacity);
    draw_quad(rs, rs->prog_panel, win_w, win_h, x, y, w, h);
}

static float measure_text(const char *txt, float px_h) {
    if (!txt) return 0.0f;
    return (float)strlen(txt) * (px_h * 0.58f);
}

static void draw_text(RenderState *rs, float win_w, float win_h,
                      const char *txt, float x, float y, float px_h,
                      float r, float g, float b, float a) {
    if (!txt || !rs->tex_font) return;
    const float cols = 16.0f, rows = 6.0f;
    float gw = px_h * 0.75f;
    float advance = px_h * 0.58f;
    float cx = x;

    glUseProgram(rs->prog_text);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, rs->tex_font);
    glUniform1i(glGetUniformLocation(rs->prog_text, "u_font"), 0);
    glUniform4f(glGetUniformLocation(rs->prog_text, "u_color"), r, g, b, a);

    for (size_t i = 0; txt[i]; i++) {
        unsigned char c = (unsigned char)txt[i];
        if (c < 32 || c > 127) c = '?';
        int idx = (int)c - 32;
        float col = (float)(idx % 16);
        float row = (float)(idx / 16);
        glUniform4f(glGetUniformLocation(rs->prog_text, "u_uv_rect"),
                    col / cols, row / rows, 1.0f / cols, 1.0f / rows);
        draw_quad(rs, rs->prog_text, win_w, win_h, cx, y, gw, px_h);
        cx += advance;
    }
}

static int load_apps_db(const char *path, AppEntry *db, int max_apps) {
    FILE *fp = fopen(path, "r");
    if (!fp) return 0;
    int count = 0;
    char line[1024];
    while (fgets(line, sizeof(line), fp) && count < max_apps) {
        line[strcspn(line, "\r\n")] = '\0';
        char *p1 = strtok(line, "|");
        char *p2 = strtok(NULL, "|");
        char *p3 = strtok(NULL, "|");
        char *p4 = strtok(NULL, "|");
        char *p5 = strtok(NULL, "|");
        if (!p1 || !p2 || !p4) continue;
        AppEntry *a = &db[count];
        memset(a, 0, sizeof(*a));
        strncpy(a->id, p1, sizeof(a->id) - 1);
        strncpy(a->name, p2, sizeof(a->name) - 1);
        if (p3) strncpy(a->icon, p3, sizeof(a->icon) - 1);
        strncpy(a->exec_cmd, p4, sizeof(a->exec_cmd) - 1);
        if (p5) str_lower_copy(a->wm_class, sizeof(a->wm_class), p5);
        count++;
    }
    fclose(fp);
    return count;
}

static AppEntry *find_app_for_wmclass(AppEntry *db, int app_count, const char *wm_class, const char *title) {
    if (!wm_class || !wm_class[0]) return NULL;
    char low[128];
    str_lower_copy(low, sizeof(low), wm_class);
    for (int i = 0; i < app_count; i++) {
        if (db[i].wm_class[0] && strcmp(db[i].wm_class, low) == 0) return &db[i];
    }
    for (int i = 0; i < app_count; i++) {
        if (ci_contains(db[i].wm_class, low) || ci_contains(low, db[i].wm_class) ||
            ci_contains(db[i].id, low) || ci_contains(db[i].name, low)) {
            return &db[i];
        }
    }
    if (title && title[0]) {
        for (int i = 0; i < app_count; i++) {
            if (strlen(db[i].name) >= 3 && ci_contains(title, db[i].name)) {
                return &db[i];
            }
        }
    }
    return NULL;
}

static int load_pinned_config(const char *path, DockIcon *icons, int max_icons) {
    FILE *fp = fopen(path, "r");
    if (!fp) return 0;
    int count = 0;
    char line[1024];
    while (fgets(line, sizeof(line), fp) && count < max_icons) {
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0] == '\0' || line[0] == '#') continue;
        char *p1 = strtok(line, "|");
        char *p2 = strtok(NULL, "|");
        char *p3 = strtok(NULL, "|");
        char *p4 = strtok(NULL, "|");
        char *p5 = strtok(NULL, "|");
        char *p6 = strtok(NULL, "|");
        if (!p1 || !p2 || !p3) continue;

        DockIcon *ic = &icons[count];
        memset(ic, 0, sizeof(*ic));
        strncpy(ic->key, p1, sizeof(ic->key) - 1);
        strncpy(ic->title, p2, sizeof(ic->title) - 1);
        strncpy(ic->icon_path, p3, sizeof(ic->icon_path) - 1);
        if (p4) strncpy(ic->exec_cmd, p4, sizeof(ic->exec_cmd) - 1);
        if (p5) str_lower_copy(ic->wm_class, sizeof(ic->wm_class), p5);
        ic->badge = p6 ? atoi(p6) : 0;
        ic->pinned = 1;
        ic->scale = 1.0f;
        ic->sx = 1.0f;
        ic->sy = 1.0f;
        ic->appear = 1.0f;
        count++;
    }
    fclose(fp);
    return count;
}

static void save_pinned_config(const char *path, DockIcon *icons, int icon_count) {
    FILE *fp = fopen(path, "w");
    if (!fp) return;
    for (int i = 0; i < icon_count; i++) {
        if (!icons[i].pinned) continue;
        fprintf(fp, "%s|%s|%s|%s|%s|%d\n",
                icons[i].key, icons[i].title, icons[i].icon_path,
                icons[i].exec_cmd, icons[i].wm_class, icons[i].badge);
    }
    fclose(fp);
}

static void ensure_icon_png(const char *icon_name, char *out_path, size_t out_n) {
    char safe[96];
    sanitize_key(safe, sizeof(safe), icon_name);
    snprintf(out_path, out_n, "assets/icons/dyn_%s.png", safe);
    if (file_exists(out_path)) return;
    char cmd[768];
    snprintf(cmd, sizeof(cmd), "python3 prepare_assets.py --icon '%s' '%s' >/dev/null 2>&1",
             icon_name, out_path);
    int rc = system(cmd);
    (void)rc;
}

static void launch_command(const char *cmd) {
    if (!cmd || cmd[0] == '\0') return;
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
}

static void focus_xwindow(Display *dpy, Window root, Window w) {
    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.window = w;
    ev.xclient.message_type = XInternAtom(dpy, "_NET_ACTIVE_WINDOW", False);
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = 2; /* pager/dock */
    ev.xclient.data.l[1] = CurrentTime;
    XSendEvent(dpy, root, False, SubstructureRedirectMask | SubstructureNotifyMask, &ev);
    XMapRaised(dpy, w);
    XFlush(dpy);
}

static void close_xwindow(Display *dpy, Window root, Window w) {
    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.xclient.type = ClientMessage;
    ev.xclient.window = w;
    ev.xclient.message_type = XInternAtom(dpy, "_NET_CLOSE_WINDOW", False);
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = CurrentTime;
    ev.xclient.data.l[1] = 2;
    XSendEvent(dpy, root, False, SubstructureRedirectMask | SubstructureNotifyMask, &ev);
    XFlush(dpy);
}

static int get_window_wm_class(Display *dpy, Window w, char *out, size_t n) {
    XClassHint ch;
    if (XGetClassHint(dpy, w, &ch)) {
        const char *cls = ch.res_class ? ch.res_class : (ch.res_name ? ch.res_name : "");
        str_lower_copy(out, n, cls);
        if (ch.res_name) XFree(ch.res_name);
        if (ch.res_class) XFree(ch.res_class);
        return out[0] != '\0';
    }
    out[0] = '\0';
    return 0;
}

static void get_window_title(Display *dpy, Window w, char *out, size_t n) {
    out[0] = '\0';
    Atom net_name = XInternAtom(dpy, "_NET_WM_NAME", False);
    Atom utf8 = XInternAtom(dpy, "UTF8_STRING", False);
    Atom actual_type;
    int actual_fmt;
    unsigned long nitems, bytes_after;
    unsigned char *prop = NULL;
    if (XGetWindowProperty(dpy, w, net_name, 0, 256, False, utf8,
                           &actual_type, &actual_fmt, &nitems, &bytes_after, &prop) == Success && prop) {
        strncpy(out, (const char *)prop, n - 1);
        out[n - 1] = '\0';
        XFree(prop);
        return;
    }
    char *name = NULL;
    if (XFetchName(dpy, w, &name) && name) {
        strncpy(out, name, n - 1);
        out[n - 1] = '\0';
        XFree(name);
    }
}

static int is_window_dock_or_desktop(Display *dpy, Window w) {
    Atom wm_type = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", False);
    Atom type_dock = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DOCK", False);
    Atom type_desk = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DESKTOP", False);
    Atom type_splash = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_SPLASH", False);
    Atom actual_type;
    int actual_fmt;
    unsigned long nitems, bytes_after;
    unsigned char *prop = NULL;
    if (XGetWindowProperty(dpy, w, wm_type, 0, 16, False, XA_ATOM,
                           &actual_type, &actual_fmt, &nitems, &bytes_after, &prop) == Success && prop) {
        Atom *atoms = (Atom *)prop;
        for (unsigned long i = 0; i < nitems; i++) {
            if (atoms[i] == type_dock || atoms[i] == type_desk || atoms[i] == type_splash) {
                XFree(prop);
                return 1;
            }
        }
        XFree(prop);
    }
    return 0;
}

static void sync_running_windows(Display *dpy, Window root, Window self_win,
                                 DockIcon *icons, int *icon_count,
                                 AppEntry *db, int app_count) {
    for (int i = 0; i < *icon_count; i++) {
        icons[i].running = 0;
        icons[i].active = 0;
        icons[i].xwin = 0;
    }

    Atom active_atom = XInternAtom(dpy, "_NET_ACTIVE_WINDOW", False);
    Atom list_atom = XInternAtom(dpy, "_NET_CLIENT_LIST", False);
    Atom actual_type;
    int actual_fmt;
    unsigned long nitems, bytes_after;
    unsigned char *prop = NULL;

    Window active_win = 0;
    if (XGetWindowProperty(dpy, root, active_atom, 0, 1, False, XA_WINDOW,
                           &actual_type, &actual_fmt, &nitems, &bytes_after, &prop) == Success && prop) {
        if (nitems > 0) active_win = ((Window *)prop)[0];
        XFree(prop);
    }

    prop = NULL;
    if (XGetWindowProperty(dpy, root, list_atom, 0, 256, False, XA_WINDOW,
                           &actual_type, &actual_fmt, &nitems, &bytes_after, &prop) != Success || !prop) {
        return;
    }

    Window *wins = (Window *)prop;
    for (unsigned long i = 0; i < nitems; i++) {
        Window w = wins[i];
        if (w == self_win || is_window_dock_or_desktop(dpy, w)) continue;

        char cls[128], title[256];
        if (!get_window_wm_class(dpy, w, cls, sizeof(cls))) continue;
        if (strcmp(cls, "aetherdock") == 0 || strcmp(cls, "liquid-glass-dock") == 0 || strcmp(cls, "nemo-desktop") == 0) continue;
        get_window_title(dpy, w, title, sizeof(title));

        /* Match existing icon */
        int match = -1;
        for (int j = 0; j < *icon_count; j++) {
            DockIcon *ic = &icons[j];
            if (ic->wm_class[0] &&
                (strcmp(ic->wm_class, cls) == 0 ||
                 ci_contains(cls, ic->wm_class) ||
                 ci_contains(ic->wm_class, cls))) {
                match = j;
                break;
            }
            if (strcmp(ic->key, "trash") == 0 && ci_contains(title, "trash")) {
                match = j;
                break;
            }
        }

        if (match >= 0) {
            icons[match].running = 1;
            if (!icons[match].xwin || w == active_win) icons[match].xwin = w;
            if (w == active_win) icons[match].active = 1;
        } else if (*icon_count < MAX_ICONS) {
            /* Dynamically add unpinned running app using our full apps.db knowledge! */
            AppEntry *app = find_app_for_wmclass(db, app_count, cls, title);
            DockIcon *ic = &icons[*icon_count];
            memset(ic, 0, sizeof(*ic));
            sanitize_key(ic->key, sizeof(ic->key), app ? app->id : cls);
            snprintf(ic->title, sizeof(ic->title), "%s", app ? app->name : (title[0] ? title : cls));
            if (strlen(ic->title) > 20) ic->title[20] = '\0';
            if (app && app->exec_cmd[0]) {
                snprintf(ic->exec_cmd, sizeof(ic->exec_cmd), "%s", app->exec_cmd);
            }
            snprintf(ic->wm_class, sizeof(ic->wm_class), "%s", cls);
            ic->pinned = 0;
            ic->running = 1;
            ic->active = (w == active_win);
            ic->xwin = w;
            ic->scale = 0.2f;
            ic->sx = 1.0f;
            ic->sy = 1.0f;
            ic->appear = 0.0f;
            ic->appear_v = 0.0f;
            ic->oy = 28.0f;

            /* Prefer the EXACT icon embedded in the running X11 window (_NET_WM_ICON) first! */
            ic->tex = load_texture_from_xwin_icon(dpy, w);
            const char *icon_name = (app && app->icon[0]) ? app->icon : cls;
            ensure_icon_png(icon_name, ic->icon_path, sizeof(ic->icon_path));
            if (!ic->tex) {
                ic->tex = load_texture_from_png_ex(ic->icon_path, 1, 1);
            }
            (*icon_count)++;
        }
    }
    XFree(prop);

    /* Remove unpinned icons whose windows are now closed */
    int widx = 0;
    for (int i = 0; i < *icon_count; i++) {
        if (!icons[i].pinned && !icons[i].running) {
            if (icons[i].tex) glDeleteTextures(1, &icons[i].tex);
            continue;
        }
        if (widx != i) icons[widx] = icons[i];
        widx++;
    }
    *icon_count = widx;
}

static const char *pos_menu_label(int pos) {
    if (pos == POS_TOP)   return "Position: Top";
    if (pos == POS_LEFT)  return "Position: Left";
    if (pos == POS_RIGHT) return "Position: Right";
    return "Position: Bottom";
}

static void load_settings(const char *path, int *theme, int *show_badges, int *autohide, int *pos) {
    *theme = 0;
    *show_badges = 0;
    *autohide = 0;
    *pos = POS_BOTTOM;
    FILE *fp = fopen(path, "r");
    if (!fp) return;
    char line[128];
    while (fgets(line, sizeof(line), fp)) {
        int val = 0;
        if (sscanf(line, "theme=%d", &val) == 1) *theme = (val >= 0 && val <= 2) ? val : 0;
        else if (sscanf(line, "show_badges=%d", &val) == 1) *show_badges = val ? 1 : 0;
        else if (sscanf(line, "autohide=%d", &val) == 1) *autohide = val ? 1 : 0;
        else if (sscanf(line, "position=%d", &val) == 1) *pos = (val >= 0 && val <= 3) ? val : POS_BOTTOM;
    }
    fclose(fp);
}

static void save_settings(const char *path, int theme, int show_badges, int autohide, int pos) {
    FILE *fp = fopen(path, "w");
    if (!fp) return;
    fprintf(fp, "theme=%d\nshow_badges=%d\nautohide=%d\nposition=%d\n",
            theme, show_badges ? 1 : 0, autohide ? 1 : 0, pos);
    fclose(fp);
}

static void set_dock_window_hints(Display *dpy, Window win) {
    Atom wm_type = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE", False);
    Atom type_dock = XInternAtom(dpy, "_NET_WM_WINDOW_TYPE_DOCK", False);
    XChangeProperty(dpy, win, wm_type, XA_ATOM, 32, PropModeReplace,
                    (unsigned char *)&type_dock, 1);

    Atom wm_state = XInternAtom(dpy, "_NET_WM_STATE", False);
    Atom states[4] = {
        XInternAtom(dpy, "_NET_WM_STATE_ABOVE", False),
        XInternAtom(dpy, "_NET_WM_STATE_STICKY", False),
        XInternAtom(dpy, "_NET_WM_STATE_SKIP_TASKBAR", False),
        XInternAtom(dpy, "_NET_WM_STATE_SKIP_PAGER", False),
    };
    XChangeProperty(dpy, win, wm_state, XA_ATOM, 32, PropModeReplace,
                    (unsigned char *)states, 4);

    XClassHint ch;
    ch.res_name = "aetherdock";
    ch.res_class = "aetherdock";
    XSetClassHint(dpy, win, &ch);
    XStoreName(dpy, win, "AetherDock");
}

/*
 * When hidden == 1 (auto-hide engaged), shrink the XFixes input region to a razor-thin
 * 2px strip right on the screen edge so users can click bottom/top/side buttons freely.
 */
static void update_input_region(Display *dpy, Window win, int win_w, int win_h, int pos,
                                float pill_x, float pill_y, float pill_w, float pill_h,
                                int hidden, const ContextMenu *menu) {
    XRectangle rects[2];
    int count = 0;

    if (hidden) {
        if (pos == POS_BOTTOM) {
            rects[count].x = (short)clampf(pill_x, 0.0f, (float)win_w);
            rects[count].y = (short)(win_h - 2);
            rects[count].width = (unsigned short)clampf(pill_w, 60.0f, (float)win_w);
            rects[count].height = 2;
        } else if (pos == POS_TOP) {
            rects[count].x = (short)clampf(pill_x, 0.0f, (float)win_w);
            rects[count].y = 0;
            rects[count].width = (unsigned short)clampf(pill_w, 60.0f, (float)win_w);
            rects[count].height = 2;
        } else if (pos == POS_LEFT) {
            rects[count].x = 0;
            rects[count].y = (short)clampf(pill_y, 0.0f, (float)win_h);
            rects[count].width = 2;
            rects[count].height = (unsigned short)clampf(pill_h, 60.0f, (float)win_h);
        } else {
            rects[count].x = (short)(win_w - 2);
            rects[count].y = (short)clampf(pill_y, 0.0f, (float)win_h);
            rects[count].width = 2;
            rects[count].height = (unsigned short)clampf(pill_h, 60.0f, (float)win_h);
        }
        count++;
    } else {
        rects[count].x = (short)clampf(pill_x - 10.0f, 0.0f, (float)win_w);
        rects[count].y = (short)clampf(pill_y - 12.0f, 0.0f, (float)win_h);
        rects[count].width = (unsigned short)(pill_w + 20.0f);
        rects[count].height = (unsigned short)(pill_h + 24.0f);
        count++;
    }

    if (menu && menu->open) {
        rects[count].x = (short)(menu->x - 6.0f);
        rects[count].y = (short)(menu->y - 6.0f);
        rects[count].width = (unsigned short)(menu->w + 12.0f);
        rects[count].height = (unsigned short)(menu->h + 12.0f);
        count++;
    }

    XserverRegion reg = XFixesCreateRegion(dpy, rects, count);
    XFixesSetWindowShapeRegion(dpy, win, ShapeInput, 0, 0, reg);
    XFixesDestroyRegion(dpy, reg);
}

static EGLConfig pick_egl_config(EGLDisplay egl_dpy, VisualID target_vid) {
    EGLConfig configs[64];
    EGLint num_cfg = 0;
    const EGLint attribs[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 8,
        EGL_NONE
    };
    if (!eglChooseConfig(egl_dpy, attribs, configs, 64, &num_cfg) || num_cfg <= 0) {
        return NULL;
    }
    for (int i = 0; i < num_cfg; i++) {
        EGLint vid = 0;
        if (eglGetConfigAttrib(egl_dpy, configs[i], EGL_NATIVE_VISUAL_ID, &vid)) {
            if ((VisualID)vid == target_vid) return configs[i];
        }
    }
    return configs[0];
}

static void reload_assets(RenderState *rs, DockIcon *icons, int icon_count) {
    if (rs->tex_wall) glDeleteTextures(1, &rs->tex_wall);
    if (rs->tex_font) glDeleteTextures(1, &rs->tex_font);
    rs->tex_wall = load_texture_from_png("assets/wallpaper.png", 1);
    rs->tex_font = load_texture_from_png_ex("assets/font.png", 1, 1);
    for (int i = 0; i < icon_count; i++) {
        if (icons[i].tex) glDeleteTextures(1, &icons[i].tex);
        icons[i].tex = load_texture_from_png_ex(icons[i].icon_path, 1, 1);
    }
}

static void place_menu_for_pos(ContextMenu *menu, int pos, float anchor_x, float anchor_y,
                               float pill_cx, float pill_cy, float pill_w, float pill_h,
                               float win_w, float win_h) {
    if (pos == POS_BOTTOM) {
        menu->x = clampf(anchor_x - menu->w * 0.5f, 12.0f, win_w - menu->w - 12.0f);
        menu->y = (pill_cy - pill_h * 0.5f) - menu->h - 16.0f;
    } else if (pos == POS_TOP) {
        menu->x = clampf(anchor_x - menu->w * 0.5f, 12.0f, win_w - menu->w - 12.0f);
        menu->y = (pill_cy + pill_h * 0.5f) + 16.0f;
    } else if (pos == POS_LEFT) {
        menu->x = (pill_cx + pill_w * 0.5f) + 16.0f;
        menu->y = clampf(anchor_y - menu->h * 0.5f, 12.0f, win_h - menu->h - 12.0f);
    } else {
        menu->x = (pill_cx - pill_w * 0.5f) - menu->w - 16.0f;
        menu->y = clampf(anchor_y - menu->h * 0.5f, 12.0f, win_h - menu->h - 12.0f);
    }
    menu->x = clampf(menu->x, 8.0f, win_w - menu->w - 8.0f);
    menu->y = clampf(menu->y, 8.0f, win_h - menu->h - 8.0f);
}

static void open_icon_menu(ContextMenu *menu, DockIcon *icons, int icon_idx,
                           int pos, float anchor_x, float anchor_y,
                           float pill_cx, float pill_cy, float pill_w, float pill_h,
                           float win_w, float win_h) {
    DockIcon *ic = &icons[icon_idx];
    menu->open = 1;
    menu->icon_idx = icon_idx;
    menu->hover_row = -1;
    menu->count = 0;

    menu->labels[menu->count] = ic->running ? "Focus Window" : "Open App";
    menu->actions[menu->count++] = ACT_OPEN_FOCUS;

    menu->labels[menu->count] = ic->pinned ? "Unpin from Dock" : "Pin to Dock";
    menu->actions[menu->count++] = ACT_PIN_TOGGLE;

    if (ic->running && ic->xwin) {
        menu->labels[menu->count] = "Close App";
        menu->actions[menu->count++] = ACT_CLOSE_APP;
    }

    menu->w = 180.0f;
    menu->row_h = 30.0f;
    menu->h = menu->count * menu->row_h + 14.0f;
    place_menu_for_pos(menu, pos, anchor_x, anchor_y, pill_cx, pill_cy, pill_w, pill_h, win_w, win_h);
}

static void open_dock_menu(ContextMenu *menu, int pos, float anchor_x, float anchor_y,
                           float pill_cx, float pill_cy, float pill_w, float pill_h,
                           float win_w, float win_h,
                           int theme, int show_badges, int autohide) {
    menu->open = 1;
    menu->icon_idx = -1;
    menu->hover_row = -1;
    menu->count = 0;

    menu->labels[menu->count] = (theme == 0) ? "* Light Glass" : "  Light Glass";
    menu->actions[menu->count++] = ACT_THEME_CLEAR;

    menu->labels[menu->count] = (theme == 1) ? "* Dark Glass" : "  Dark Glass";
    menu->actions[menu->count++] = ACT_THEME_DARK;

    menu->labels[menu->count] = (theme == 2) ? "* Aurora Glass" : "  Aurora Glass";
    menu->actions[menu->count++] = ACT_THEME_AURORA;

    menu->labels[menu->count] = pos_menu_label(pos);
    menu->actions[menu->count++] = ACT_CYCLE_POS;

    menu->labels[menu->count] = autohide ? "Auto-hide: On" : "Auto-hide: Off";
    menu->actions[menu->count++] = ACT_TOGGLE_AUTOHIDE;

    menu->labels[menu->count] = show_badges ? "Badges: On" : "Badges: Off";
    menu->actions[menu->count++] = ACT_TOGGLE_BADGES;

    menu->labels[menu->count] = "Reload Icons";
    menu->actions[menu->count++] = ACT_RELOAD_ICONS;

    menu->labels[menu->count] = "Quit Dock";
    menu->actions[menu->count++] = ACT_QUIT_DOCK;

    menu->w = 188.0f;
    menu->row_h = 30.0f;
    menu->h = menu->count * menu->row_h + 14.0f;
    place_menu_for_pos(menu, pos, anchor_x, anchor_y, pill_cx, pill_cy, pill_w, pill_h, win_w, win_h);
}

static int count_pinned(const DockIcon *icons, int icon_count) {
    int p = 0;
    for (int i = 0; i < icon_count; i++) if (icons[i].pinned) p++;
    return p;
}

static float compute_slot_x(int idx, int icon_count, int pinned_count,
                            float pill_cx, float step, float div_gap) {
    int has_div = (pinned_count > 0 && pinned_count < icon_count);
    float total_span = (icon_count - 1) * step + (has_div ? div_gap : 0.0f);
    float start_x = pill_cx - total_span * 0.5f;
    float x = start_x + idx * step;
    if (has_div && idx >= pinned_count) x += div_gap;
    return x;
}

static void compute_dock_layout(int pos, int screen_w, int screen_h, float pill_thick,
                                int *win_w, int *win_h, int *win_x, int *win_y,
                                float *pill_cx, float *pill_cy) {
    const int margin_edge = 8;
    const int room_inward = 290;
    const int room_shadow = 28;
    if (pos == POS_BOTTOM) {
        *win_w = (screen_w < 1420) ? screen_w : 1420;
        *win_h = (int)ceilf(pill_thick + room_inward + room_shadow);
        *win_x = (screen_w - *win_w) / 2;
        *win_y = screen_h - *win_h;
        *pill_cx = *win_w * 0.5f;
        *pill_cy = *win_h - margin_edge - pill_thick * 0.5f;
    } else if (pos == POS_TOP) {
        *win_w = (screen_w < 1420) ? screen_w : 1420;
        *win_h = (int)ceilf(pill_thick + room_inward + room_shadow);
        *win_x = (screen_w - *win_w) / 2;
        *win_y = 0;
        *pill_cx = *win_w * 0.5f;
        *pill_cy = margin_edge + pill_thick * 0.5f;
    } else if (pos == POS_LEFT) {
        *win_w = (int)ceilf(pill_thick + room_inward + room_shadow);
        *win_h = (screen_h < 1040) ? screen_h : 1040;
        *win_x = 0;
        *win_y = (screen_h - *win_h) / 2;
        *pill_cx = margin_edge + pill_thick * 0.5f;
        *pill_cy = *win_h * 0.5f;
    } else {
        *win_w = (int)ceilf(pill_thick + room_inward + room_shadow);
        *win_h = (screen_h < 1040) ? screen_h : 1040;
        *win_x = screen_w - *win_w;
        *win_y = (screen_h - *win_h) / 2;
        *pill_cx = *win_w - margin_edge - pill_thick * 0.5f;
        *pill_cy = *win_h * 0.5f;
    }
}

int main(void) {
    Display *dpy = XOpenDisplay(NULL);
    if (!dpy) {
        fprintf(stderr, "Error: cannot open X11 display.\n");
        return 1;
    }

    int screen = DefaultScreen(dpy);
    Window root = RootWindow(dpy, screen);
    int screen_w = DisplayWidth(dpy, screen);
    int screen_h = DisplayHeight(dpy, screen);

    /* Load complete installed app database + persistent pinned layout */
    static AppEntry apps_db[MAX_APPS];
    int app_count = load_apps_db("assets/apps.db", apps_db, MAX_APPS);

    DockIcon icons[MAX_ICONS];
    int icon_count = load_pinned_config("assets/pinned.conf", icons, MAX_ICONS);
    if (icon_count <= 0) {
        fprintf(stderr, "No icons found in assets/pinned.conf. Run ./prepare_assets.py first.\n");
        XCloseDisplay(dpy);
        return 1;
    }

    /* Load settings early so initial window starts at the exact saved edge */
    int theme = 0, show_badges = 0, autohide = 0, dock_pos = POS_BOTTOM;
    load_settings("assets/settings.conf", &theme, &show_badges, &autohide, &dock_pos);

    /* Geometry constants */
    const float icon_base = 64.0f;
    const float icon_gap = 14.0f;
    const float step = icon_base + icon_gap;
    const float div_gap = 20.0f;
    const float pill_pad_x = 30.0f;
    const float pill_pad_y = 14.0f;
    const float pill_thick = icon_base + pill_pad_y * 2.0f;
    const float pill_radius = pill_thick * 0.42f;

    int win_w = 0, win_h = 0, win_x = 0, win_y = 0;
    float pill_cx = 0.0f, pill_cy = 0.0f;
    compute_dock_layout(dock_pos, screen_w, screen_h, pill_thick,
                        &win_w, &win_h, &win_x, &win_y, &pill_cx, &pill_cy);

    /* Initial animated pill length along the main axis */
    float cur_pill_len = icon_count * icon_base + (icon_count - 1) * icon_gap + pill_pad_x * 2.0f;
    float pill_len_v = 0.0f;

    /* 32-bit ARGB TrueColor visual */
    XVisualInfo vinfo;
    if (!XMatchVisualInfo(dpy, screen, 32, TrueColor, &vinfo)) {
        XMatchVisualInfo(dpy, screen, DefaultDepth(dpy, screen), TrueColor, &vinfo);
    }

    Colormap cmap = XCreateColormap(dpy, root, vinfo.visual, AllocNone);
    XSetWindowAttributes swa;
    memset(&swa, 0, sizeof(swa));
    swa.colormap = cmap;
    swa.border_pixel = 0;
    swa.background_pixel = 0;
    swa.event_mask = ExposureMask | KeyPressMask | ButtonPressMask | ButtonReleaseMask |
                     PointerMotionMask | EnterWindowMask | LeaveWindowMask;

    Window win = XCreateWindow(
        dpy, root, win_x, win_y, (unsigned int)win_w, (unsigned int)win_h,
        0, vinfo.depth, InputOutput, vinfo.visual,
        CWColormap | CWBorderPixel | CWBackPixel | CWEventMask, &swa
    );

    set_dock_window_hints(dpy, win);
    Atom wm_delete = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(dpy, win, &wm_delete, 1);

    XMapWindow(dpy, win);
    XMoveWindow(dpy, win, win_x, win_y);
    XFlush(dpy);

    /* EGL + OpenGL ES 2.0 */
    EGLDisplay egl_dpy = eglGetDisplay((EGLNativeDisplayType)dpy);
    if (egl_dpy == EGL_NO_DISPLAY || !eglInitialize(egl_dpy, NULL, NULL)) {
        fprintf(stderr, "EGL initialization failed.\n");
        return 1;
    }
    EGLConfig egl_cfg = pick_egl_config(egl_dpy, vinfo.visualid);
    EGLSurface egl_surf = eglCreateWindowSurface(egl_dpy, egl_cfg, (EGLNativeWindowType)win, NULL);
    const EGLint ctx_attribs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    EGLContext egl_ctx = eglCreateContext(egl_dpy, egl_cfg, EGL_NO_CONTEXT, ctx_attribs);
    eglMakeCurrent(egl_dpy, egl_surf, egl_surf, egl_ctx);
    eglSwapInterval(egl_dpy, 1);

    RenderState rs;
    memset(&rs, 0, sizeof(rs));
    rs.prog_glass = build_program(QUAD_VERT_SRC, GLASS_FRAG_SRC);
    rs.prog_icon  = build_program(QUAD_VERT_SRC, ICON_FRAG_SRC);
    rs.prog_lens  = build_program(QUAD_VERT_SRC, LENS_FRAG_SRC);
    rs.prog_badge = build_program(QUAD_VERT_SRC, BADGE_FRAG_SRC);
    rs.prog_dot   = build_program(QUAD_VERT_SRC, DOT_FRAG_SRC);
    rs.prog_panel = build_program(QUAD_VERT_SRC, UI_PANEL_FRAG_SRC);
    rs.prog_text  = build_program(QUAD_VERT_SRC, TEXT_FRAG_SRC);
    rs.prog_particle = build_program(QUAD_VERT_SRC, PARTICLE_FRAG_SRC);
    create_quad_vbo(&rs);
    reload_assets(&rs, icons, icon_count);

    /* Advertise XDND v5 support so users can drag any .desktop app straight into the dock */
    Atom xdnd_aware = XInternAtom(dpy, "XdndAware", False);
    Atom xdnd_enter = XInternAtom(dpy, "XdndEnter", False);
    Atom xdnd_position = XInternAtom(dpy, "XdndPosition", False);
    Atom xdnd_status = XInternAtom(dpy, "XdndStatus", False);
    Atom xdnd_drop = XInternAtom(dpy, "XdndDrop", False);
    Atom xdnd_finished = XInternAtom(dpy, "XdndFinished", False);
    Atom xdnd_selection = XInternAtom(dpy, "XdndSelection", False);
    Atom xdnd_action_copy = XInternAtom(dpy, "XdndActionCopy", False);
    Atom uri_list_atom = XInternAtom(dpy, "text/uri-list", False);
    Atom xdnd_prop = XInternAtom(dpy, "LIQUID_DOCK_XDND_PROP", False);
    Atom xdnd_version = 5;
    XChangeProperty(dpy, win, xdnd_aware, XA_ATOM, 32, PropModeReplace,
                    (unsigned char *)&xdnd_version, 1);
    Window xdnd_source = 0;

    Particle particles[MAX_PARTICLES];
    memset(particles, 0, sizeof(particles));
    float bubble_accum = 0.0f;

    char active_icon_theme[128];
    read_icon_theme(active_icon_theme, sizeof(active_icon_theme));
    float last_theme_check = 0.0f;
    srand((unsigned int)time(NULL));

    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    /* Sync open windows right away */
    sync_running_windows(dpy, root, win, icons, &icon_count, apps_db, app_count);

    int running = 1;
    float hide_off = 0.0f, hide_off_v = 0.0f;
    int last_shape_hidden = -1;
    int last_shape_pos = -1;
    ContextMenu menu;
    memset(&menu, 0, sizeof(menu));

    int cursor_inside = 0;
    float cursor_x = pill_cx, cursor_y = pill_cy;
    float smooth_cx = pill_cx, smooth_cy = pill_cy;
    float prev_cx = pill_cx;
    float cursor_vx = 0.0f;
    float cursor_active = 0.0f;
    float wave_energy = 0.0f;

    float lens_x = pill_cx, lens_vx = 0.0f;
    float lens_y = pill_cy, lens_vy = 0.0f;
    float lens_w = icon_base + 18.0f, lens_w_v = 0.0f;
    float lens_h = icon_base + 18.0f, lens_h_v = 0.0f;
    float lens_op = 0.0f;
    float tooltip_op = 0.0f;
    int last_hovered_idx = -1;

    int drag_idx = -1;
    float drag_start_x = 0.0f;
    int drag_moved = 0;

    float start_t = now_sec();
    float last_t = start_t;
    float last_sync_t = 0.0f;
    float last_shape_w = -1.0f;
    int last_shape_menu = 0;

    printf("Liquid Glass Dock (Phase 2) running — %d pinned icons, %d apps indexed.\n",
           icon_count, app_count);
    printf("Controls: Hover (wave/tooltip) | Left-click (launch/focus/minimize) | Drag (reorder & save) | Right-click (menu)\n");

    while (running) {
        while (XPending(dpy)) {
            XEvent ev;
            XNextEvent(dpy, &ev);
            if (ev.type == ClientMessage && (Atom)ev.xclient.data.l[0] == wm_delete) {
                running = 0;
            } else if (ev.type == ClientMessage && ev.xclient.message_type == xdnd_enter) {
                xdnd_source = (Window)ev.xclient.data.l[0];
            } else if (ev.type == ClientMessage && ev.xclient.message_type == xdnd_position) {
                Window src = (Window)ev.xclient.data.l[0];
                XEvent reply;
                memset(&reply, 0, sizeof(reply));
                reply.xclient.type = ClientMessage;
                reply.xclient.display = dpy;
                reply.xclient.window = src;
                reply.xclient.message_type = xdnd_status;
                reply.xclient.format = 32;
                reply.xclient.data.l[0] = (long)win;
                reply.xclient.data.l[1] = 1; /* accept drop */
                reply.xclient.data.l[2] = 0;
                reply.xclient.data.l[3] = 0;
                reply.xclient.data.l[4] = (long)xdnd_action_copy;
                XSendEvent(dpy, src, False, NoEventMask, &reply);
                XFlush(dpy);
            } else if (ev.type == ClientMessage && ev.xclient.message_type == xdnd_drop) {
                xdnd_source = (Window)ev.xclient.data.l[0];
                Time ts = (Time)ev.xclient.data.l[2];
                XConvertSelection(dpy, xdnd_selection, uri_list_atom, xdnd_prop, win, ts);
                XFlush(dpy);
            } else if (ev.type == SelectionNotify && ev.xselection.property == xdnd_prop) {
                Atom actual_type;
                int actual_fmt;
                unsigned long nitems, bytes_after;
                unsigned char *prop = NULL;
                int accepted = 0;
                if (XGetWindowProperty(dpy, win, xdnd_prop, 0, 8192, True, AnyPropertyType,
                                       &actual_type, &actual_fmt, &nitems, &bytes_after, &prop) == Success && prop) {
                    char *buf = (char *)prop;
                    char *line = strtok(buf, "\r\n");
                    while (line) {
                        if (strncmp(line, "file://", 7) == 0) {
                            char path[768];
                            snprintf(path, sizeof(path), "%.767s", line + 7);
                            url_decode_inplace(path);
                            size_t len = strlen(path);
                            if (len > 8 && strcmp(path + len - 8, ".desktop") == 0) {
                                if (pin_dropped_desktop_file(path, icons, &icon_count)) {
                                    accepted = 1;
                                }
                            }
                        }
                        line = strtok(NULL, "\r\n");
                    }
                    XFree(prop);
                }
                if (xdnd_source) {
                    XEvent fin;
                    memset(&fin, 0, sizeof(fin));
                    fin.xclient.type = ClientMessage;
                    fin.xclient.display = dpy;
                    fin.xclient.window = xdnd_source;
                    fin.xclient.message_type = xdnd_finished;
                    fin.xclient.format = 32;
                    fin.xclient.data.l[0] = (long)win;
                    fin.xclient.data.l[1] = accepted ? 1 : 0;
                    fin.xclient.data.l[2] = accepted ? (long)xdnd_action_copy : 0;
                    XSendEvent(dpy, xdnd_source, False, NoEventMask, &fin);
                    XFlush(dpy);
                    xdnd_source = 0;
                }
            } else if (ev.type == KeyPress) {
                KeySym ks = XLookupKeysym(&ev.xkey, 0);
                if (ks == XK_Escape) {
                    if (menu.open) menu.open = 0;
                    else running = 0;
                } else if (ks == XK_q || ks == XK_Q) {
                    running = 0;
                } else if (ks == XK_1) {
                    theme = 0;
                    save_settings("assets/settings.conf", theme, show_badges, autohide, dock_pos);
                } else if (ks == XK_2) {
                    theme = 1;
                    save_settings("assets/settings.conf", theme, show_badges, autohide, dock_pos);
                } else if (ks == XK_3) {
                    theme = 2;
                    save_settings("assets/settings.conf", theme, show_badges, autohide, dock_pos);
                } else if (ks == XK_p || ks == XK_P) {
                    dock_pos = (dock_pos + 1) % 4;
                    compute_dock_layout(dock_pos, screen_w, screen_h, pill_thick,
                                        &win_w, &win_h, &win_x, &win_y, &pill_cx, &pill_cy);
                    XMoveResizeWindow(dpy, win, win_x, win_y, (unsigned int)win_w, (unsigned int)win_h);
                    XFlush(dpy);
                    last_shape_pos = -1;
                    hide_off = 0.0f;
                    hide_off_v = 0.0f;
                    save_settings("assets/settings.conf", theme, show_badges, autohide, dock_pos);
                } else if (ks == XK_b || ks == XK_B) {
                    show_badges = !show_badges;
                    save_settings("assets/settings.conf", theme, show_badges, autohide, dock_pos);
                } else if (ks == XK_h || ks == XK_H) {
                    autohide = !autohide;
                    save_settings("assets/settings.conf", theme, show_badges, autohide, dock_pos);
                } else if (ks == XK_r || ks == XK_R) {
                    reload_assets(&rs, icons, icon_count);
                }
            } else if (ev.type == EnterNotify) {
                cursor_inside = 1;
            } else if (ev.type == LeaveNotify) {
                cursor_inside = 0;
                if (drag_idx < 0) cursor_vx = 0.0f;
            } else if (ev.type == MotionNotify) {
                cursor_inside = 1;
                cursor_x = (float)ev.xmotion.x;
                cursor_y = (float)ev.xmotion.y;

                if (menu.open) {
                    if (cursor_x >= menu.x && cursor_x <= menu.x + menu.w &&
                        cursor_y >= menu.y + 7.0f && cursor_y <= menu.y + menu.h - 7.0f) {
                        menu.hover_row = (int)((cursor_y - (menu.y + 7.0f)) / menu.row_h);
                        if (menu.hover_row < 0 || menu.hover_row >= menu.count) menu.hover_row = -1;
                    } else {
                        menu.hover_row = -1;
                    }
                }

                if (drag_idx >= 0) {
                    int is_v = (dock_pos == POS_LEFT || dock_pos == POS_RIGHT);
                    float c_main = is_v ? cursor_y : cursor_x;
                    float p_center = is_v ? pill_cy : pill_cx;
                    if (fabsf(c_main - drag_start_x) > 8.0f) drag_moved = 1;
                    icons[drag_idx].drag_x = c_main;

                    int pinned_cnt = count_pinned(icons, icon_count);
                    if (icons[drag_idx].pinned && pinned_cnt > 1) {
                        int best_slot = drag_idx;
                        float best_d = 9999.0f;
                        for (int k = 0; k < pinned_cnt; k++) {
                            float s = compute_slot_x(k, icon_count, pinned_cnt, p_center, step, div_gap);
                            float d = fabsf(c_main - s);
                            if (d < best_d) {
                                best_d = d;
                                best_slot = k;
                            }
                        }
                        if (best_slot != drag_idx) {
                            DockIcon tmp = icons[drag_idx];
                            if (best_slot > drag_idx) {
                                for (int k = drag_idx; k < best_slot; k++) icons[k] = icons[k + 1];
                            } else {
                                for (int k = drag_idx; k > best_slot; k--) icons[k] = icons[k - 1];
                            }
                            icons[best_slot] = tmp;
                            icons[drag_idx].sx_v += 4.2f;
                            icons[drag_idx].sy_v -= 3.2f;
                            drag_idx = best_slot;
                            icons[drag_idx].dragging = 1;
                        }
                    }
                }
            } else if (ev.type == ButtonPress) {
                float mx = (float)ev.xbutton.x;
                float my = (float)ev.xbutton.y;
                int pinned_cnt = count_pinned(icons, icon_count);

                if (ev.xbutton.button == Button1 && menu.open) {
                    if (mx >= menu.x && mx <= menu.x + menu.w &&
                        my >= menu.y + 7.0f && my <= menu.y + menu.h - 7.0f) {
                        int row = (int)((my - (menu.y + 7.0f)) / menu.row_h);
                        if (row >= 0 && row < menu.count) {
                            int act = menu.actions[row];
                            DockIcon *ic = (menu.icon_idx >= 0 && menu.icon_idx < icon_count)
                                           ? &icons[menu.icon_idx] : NULL;
                            if (act == ACT_OPEN_FOCUS && ic) {
                                if (ic->running && ic->xwin) focus_xwindow(dpy, root, ic->xwin);
                                else launch_command(ic->exec_cmd);
                            } else if (act == ACT_PIN_TOGGLE && ic) {
                                if (ic->pinned && pinned_cnt > 1) {
                                    ic->pinned = 0;
                                    if (!ic->running) {
                                        if (ic->tex) glDeleteTextures(1, &ic->tex);
                                        for (int k = menu.icon_idx; k < icon_count - 1; k++) icons[k] = icons[k + 1];
                                        icon_count--;
                                    }
                                } else if (!ic->pinned) {
                                    ic->pinned = 1;
                                    DockIcon tmp = *ic;
                                    for (int k = menu.icon_idx; k > pinned_cnt; k--) icons[k] = icons[k - 1];
                                    icons[pinned_cnt] = tmp;
                                }
                                save_pinned_config("assets/pinned.conf", icons, icon_count);
                            } else if (act == ACT_THEME_CLEAR) {
                                theme = 0;
                                save_settings("assets/settings.conf", theme, show_badges, autohide, dock_pos);
                            } else if (act == ACT_THEME_DARK) {
                                theme = 1;
                                save_settings("assets/settings.conf", theme, show_badges, autohide, dock_pos);
                            } else if (act == ACT_THEME_AURORA) {
                                theme = 2;
                                save_settings("assets/settings.conf", theme, show_badges, autohide, dock_pos);
                            } else if (act == ACT_CYCLE_POS) {
                                dock_pos = (dock_pos + 1) % 4;
                                compute_dock_layout(dock_pos, screen_w, screen_h, pill_thick,
                                                    &win_w, &win_h, &win_x, &win_y, &pill_cx, &pill_cy);
                                XMoveResizeWindow(dpy, win, win_x, win_y, (unsigned int)win_w, (unsigned int)win_h);
                                XFlush(dpy);
                                last_shape_pos = -1;
                                hide_off = 0.0f;
                                hide_off_v = 0.0f;
                                save_settings("assets/settings.conf", theme, show_badges, autohide, dock_pos);
                            } else if (act == ACT_TOGGLE_BADGES) {
                                show_badges = !show_badges;
                                save_settings("assets/settings.conf", theme, show_badges, autohide, dock_pos);
                            } else if (act == ACT_TOGGLE_AUTOHIDE) {
                                autohide = !autohide;
                                save_settings("assets/settings.conf", theme, show_badges, autohide, dock_pos);
                            } else if (act == ACT_RELOAD_ICONS) {
                                refresh_theme_icons(&rs, icons, icon_count);
                            } else if (act == ACT_CLOSE_APP && ic && ic->xwin) {
                                close_xwindow(dpy, root, ic->xwin);
                            } else if (act == ACT_QUIT_DOCK) {
                                running = 0;
                            }
                        }
                    }
                    menu.open = 0;
                    continue;
                }

                /* Hit-test dock icons (horizontal or vertical) */
                int is_v = (dock_pos == POS_LEFT || dock_pos == POS_RIGHT);
                float cur_pw = is_v ? pill_thick : cur_pill_len;
                float cur_ph = is_v ? cur_pill_len : pill_thick;
                int hit = -1;
                float best_d = 9999.0f;
                for (int i = 0; i < icon_count; i++) {
                    float slot = compute_slot_x(i, icon_count, pinned_cnt, is_v ? pill_cy : pill_cx, step, div_gap);
                    float ix = is_v ? (pill_cx + icons[i].ox) : (slot + icons[i].ox);
                    float iy = is_v ? (slot + icons[i].oy) : (pill_cy + icons[i].oy);
                    float d_main = is_v ? fabsf(my - iy) : fabsf(mx - ix);
                    float d_cross = is_v ? fabsf(mx - ix) : fabsf(my - iy);
                    if (d_main < icon_base * 0.62f && d_cross < icon_base * 0.72f && d_main < best_d) {
                        best_d = d_main;
                        hit = i;
                    }
                }

                if (ev.xbutton.button == Button3) {
                    if (hit >= 0) {
                        float slot = compute_slot_x(hit, icon_count, pinned_cnt, is_v ? pill_cy : pill_cx, step, div_gap);
                        float ix = is_v ? (pill_cx + icons[hit].ox) : (slot + icons[hit].ox);
                        float iy = is_v ? (slot + icons[hit].oy) : (pill_cy + icons[hit].oy);
                        open_icon_menu(&menu, icons, hit, dock_pos, ix, iy,
                                       pill_cx, pill_cy, cur_pw, cur_ph, (float)win_w, (float)win_h);
                    } else {
                        open_dock_menu(&menu, dock_pos, mx, my,
                                       pill_cx, pill_cy, cur_pw, cur_ph, (float)win_w, (float)win_h,
                                       theme, show_badges, autohide);
                    }
                    continue;
                }

                if (ev.xbutton.button == Button1 && hit >= 0) {
                    drag_idx = hit;
                    drag_start_x = is_v ? my : mx;
                    drag_moved = 0;
                    icons[hit].dragging = 1;
                    icons[hit].drag_x = is_v ? my : mx;
                    icons[hit].sx_v += 5.5f;
                    icons[hit].sy_v -= 5.0f;
                    if (is_v) icons[hit].ox_v += (dock_pos == POS_LEFT) ? -180.0f : 180.0f;
                    else      icons[hit].oy_v += (dock_pos == POS_TOP)  ? -180.0f : 180.0f;
                } else {
                    menu.open = 0;
                }
            } else if (ev.type == ButtonRelease && ev.xbutton.button == Button1) {
                if (drag_idx >= 0) {
                    DockIcon *ic = &icons[drag_idx];
                    ic->dragging = 0;
                    if (!drag_moved) {
                        /* Exact Phase 1 juicy bounce impulse! */
                        ic->oy_v -= 460.0f;
                        ic->sx_v -= 3.8f;
                        ic->sy_v += 4.6f;
                        ic->scale_v += 2.2f;
                        wave_energy = fminf(1.8f, wave_energy + 0.9f);

                        if (ic->running && ic->xwin) {
                            if (ic->active) {
                                XIconifyWindow(dpy, ic->xwin, screen);
                                XFlush(dpy);
                            } else {
                                focus_xwindow(dpy, root, ic->xwin);
                            }
                        } else {
                            launch_command(ic->exec_cmd);
                        }
                    } else {
                        ic->sx_v += 3.2f;
                        ic->sy_v -= 2.4f;
                        save_pinned_config("assets/pinned.conf", icons, icon_count);
                    }
                    drag_idx = -1;
                    drag_moved = 0;
                }
            }
        }

        float cur_t = now_sec();
        float dt = clampf(cur_t - last_t, 0.001f, 0.033f);
        last_t = cur_t;
        float elapsed = cur_t - start_t;

        /* Periodic live window tracking (~4 Hz) + icon theme watcher (~0.4 Hz) */
        if (drag_idx < 0 && !menu.open && (cur_t - last_sync_t) > 0.25f) {
            last_sync_t = cur_t;
            sync_running_windows(dpy, root, win, icons, &icon_count, apps_db, app_count);
        }
        if ((cur_t - last_theme_check) > 2.5f) {
            last_theme_check = cur_t;
            char cur_theme[128];
            read_icon_theme(cur_theme, sizeof(cur_theme));
            if (cur_theme[0] && strcmp(cur_theme, active_icon_theme) != 0) {
                snprintf(active_icon_theme, sizeof(active_icon_theme), "%.127s", cur_theme);
                refresh_theme_icons(&rs, icons, icon_count);
            }
        }

        int is_v = (dock_pos == POS_LEFT || dock_pos == POS_RIGHT);
        int pinned_cnt = count_pinned(icons, icon_count);
        int has_div = (pinned_cnt > 0 && pinned_cnt < icon_count);
        float target_pill_len = icon_count * icon_base + (icon_count - 1) * icon_gap +
                                (has_div ? div_gap : 0.0f) + pill_pad_x * 2.0f;
        step_spring(&cur_pill_len, &pill_len_v, target_pill_len, 260.0f, 22.0f, dt);

        float cur_pill_w = is_v ? pill_thick : cur_pill_len;
        float cur_pill_h = is_v ? cur_pill_len : pill_thick;

        /* 100% off-screen spring auto-hide with a razor-thin 2px edge trigger strip */
        int want_hidden = (autohide && !cursor_inside && !menu.open && drag_idx < 0);
        float hide_target = want_hidden ? (pill_thick + 56.0f) : 0.0f;
        step_spring(&hide_off, &hide_off_v, hide_target, 240.0f, 24.0f, dt);

        float hide_dx = 0.0f, hide_dy = 0.0f;
        if (dock_pos == POS_BOTTOM) hide_dy = hide_off;
        else if (dock_pos == POS_TOP) hide_dy = -hide_off;
        else if (dock_pos == POS_LEFT) hide_dx = -hide_off;
        else hide_dx = hide_off;

        float draw_cx = pill_cx + hide_dx;
        float draw_cy = pill_cy + hide_dy;

        /* Shrink XFixes input region to a 2px edge strip when hidden so bottom/side buttons stay clickable! */
        if (fabsf(cur_pill_len - last_shape_w) > 3.0f || menu.open != last_shape_menu ||
            want_hidden != last_shape_hidden || dock_pos != last_shape_pos) {
            update_input_region(dpy, win, win_w, win_h, dock_pos,
                                pill_cx - cur_pill_w * 0.5f, pill_cy - cur_pill_h * 0.5f,
                                cur_pill_w, cur_pill_h, want_hidden, &menu);
            last_shape_w = cur_pill_len;
            last_shape_menu = menu.open;
            last_shape_hidden = want_hidden;
            last_shape_pos = dock_pos;
        }

        /* Smooth cursor tracking & velocity along main axis */
        smooth_cx += (cursor_x - smooth_cx) * clampf(dt * 18.0f, 0.0f, 1.0f);
        smooth_cy += (cursor_y - smooth_cy) * clampf(dt * 18.0f, 0.0f, 1.0f);
        float cur_main = is_v ? cursor_y : cursor_x;
        float raw_vx = (cur_main - prev_cx) / dt;
        prev_cx = cur_main;
        cursor_vx += (raw_vx - cursor_vx) * clampf(dt * 14.0f, 0.0f, 1.0f);

        float speed = fabsf(cursor_vx);
        int in_dock_band = cursor_inside && !menu.open && !want_hidden &&
                           cursor_x > pill_cx - cur_pill_w * 0.56f &&
                           cursor_x < pill_cx + cur_pill_w * 0.56f &&
                           cursor_y > pill_cy - cur_pill_h * 0.56f &&
                           cursor_y < pill_cy + cur_pill_h * 0.56f;

        float target_active = (in_dock_band || drag_idx >= 0) ? 1.0f : 0.0f;
        cursor_active += (target_active - cursor_active) * clampf(dt * 10.0f, 0.0f, 1.0f);

        float target_wave = clampf(speed / 1200.0f, 0.0f, 1.5f) * cursor_active;
        wave_energy += (target_wave - wave_energy) * clampf(dt * (target_wave > wave_energy ? 16.0f : 4.2f), 0.0f, 1.0f);

        int hovered_idx = -1;
        float nearest = 9999.0f;
        float axis_center = is_v ? pill_cy : pill_cx;
        if (in_dock_band || drag_idx >= 0) {
            for (int i = 0; i < icon_count; i++) {
                float base_s = compute_slot_x(i, icon_count, pinned_cnt, axis_center, step, div_gap);
                float d = fabsf(cur_main - base_s);
                if (d < nearest) {
                    nearest = d;
                    hovered_idx = i;
                }
            }
        }
        if (hovered_idx >= 0) last_hovered_idx = hovered_idx;

        /* Update per-icon springs (horizontal or vertical with inward lift) */
        for (int i = 0; i < icon_count; i++) {
            DockIcon *ic = &icons[i];
            float base_s = compute_slot_x(i, icon_count, pinned_cnt, axis_center, step, div_gap);

            float t_scale = 1.0f;
            float t_ox = 0.0f;
            float t_oy = 0.0f;
            float t_hover = 0.0f;
            float lift_sign = (dock_pos == POS_TOP || dock_pos == POS_LEFT) ? 1.0f : -1.0f;

            if (ic->dragging) {
                t_scale = 1.24f;
                if (is_v) { t_oy = ic->drag_x - base_s; t_ox = lift_sign * 18.0f; }
                else      { t_ox = ic->drag_x - base_s; t_oy = lift_sign * 18.0f; }
                t_hover = 1.0f;
            } else if (in_dock_band) {
                float dist = fabsf(cur_main - base_s);
                float influence = expf(-(dist * dist) / (115.0f * 115.0f));
                t_scale = 1.0f + influence * 0.34f;
                float push = ((base_s < cur_main) ? -1.0f : 1.0f) * sinf(clampf(dist / 130.0f, 0.0f, 1.0f) * PI_F) * 14.0f;
                if (is_v) { t_oy = push; t_ox = lift_sign * influence * 18.0f; }
                else      { t_ox = push; t_oy = lift_sign * influence * 18.0f; }
                t_hover = influence;
            }

            float stretch = clampf(speed / 2200.0f, 0.0f, 0.24f) * t_hover;
            float vert_bounce = clampf(fabsf(is_v ? ic->ox_v : ic->oy_v) / 1400.0f, 0.0f, 0.20f);
            float t_sx = is_v ? (1.0f - stretch * 0.65f + vert_bounce) : (1.0f + stretch - vert_bounce * 0.65f);
            float t_sy = 1.0f / clampf(t_sx, 0.72f, 1.38f);

            step_spring(&ic->appear, &ic->appear_v, 1.0f, 240.0f, 18.0f, dt);
            step_spring(&ic->scale,  &ic->scale_v,  t_scale * ic->appear, 320.0f, 20.0f, dt);
            step_spring(&ic->ox,     &ic->ox_v,     t_ox, (ic->dragging && !is_v) ? 560.0f : 260.0f, (ic->dragging && !is_v) ? 30.0f : 18.0f, dt);
            step_spring(&ic->oy,     &ic->oy_v,     t_oy, (ic->dragging && is_v) ? 560.0f : 300.0f, (ic->dragging && is_v) ? 30.0f : 17.0f, dt);
            step_spring(&ic->sx,     &ic->sx_v,     t_sx, 400.0f, 16.0f, dt);
            step_spring(&ic->sy,     &ic->sy_v,     t_sy, 400.0f, 16.0f, dt);
            step_spring(&ic->hover,  &ic->hover_v,  t_hover, 280.0f, 22.0f, dt);

            ic->squash_wave = clampf(stretch * 3.8f + wave_energy * t_hover * 0.7f, 0.0f, 1.4f);
        }

        /* Update wavy liquid squircle lens */
        if (hovered_idx >= 0) {
            DockIcon *h = &icons[hovered_idx];
            float slot = compute_slot_x(hovered_idx, icon_count, pinned_cnt, is_v ? draw_cy : draw_cx, step, div_gap);
            float target_lx = is_v ? (draw_cx + h->ox) : (slot + h->ox);
            float target_ly = is_v ? (slot + h->oy) : (draw_cy + h->oy);
            float stretch_s = clampf(fabsf(is_v ? lens_vy : lens_vx) / 28.0f, 0.0f, 44.0f);
            float target_lw = icon_base * h->scale + 18.0f + (is_v ? -stretch_s * 0.28f : stretch_s);
            float target_lh = icon_base * h->scale + 18.0f + (is_v ? stretch_s : -stretch_s * 0.28f);

            step_spring(&lens_x, &lens_vx, target_lx, 260.0f, 16.0f, dt);
            step_spring(&lens_y, &lens_vy, target_ly, 260.0f, 18.0f, dt);
            step_spring(&lens_w, &lens_w_v, target_lw, 290.0f, 18.0f, dt);
            step_spring(&lens_h, &lens_h_v, target_lh, 290.0f, 18.0f, dt);
        }
        lens_op += (cursor_active - lens_op) * clampf(dt * 12.0f, 0.0f, 1.0f);
        float target_tip = (in_dock_band && hovered_idx >= 0 && drag_idx < 0 && !menu.open) ? 1.0f : 0.0f;
        tooltip_op += (target_tip - tooltip_op) * clampf(dt * 12.0f, 0.0f, 1.0f);

        /* Spawn delicate oxygen bubbles & ice-drop glitter when cursor moves across dock */
        if (in_dock_band) {
            float rate = 4.0f + clampf(speed / 95.0f, 0.0f, 22.0f);
            bubble_accum += rate * dt;
            while (bubble_accum >= 1.0f) {
                bubble_accum -= 1.0f;
                spawn_bubble(particles, cursor_x, cursor_y, cursor_vx);
            }
        }
        for (int i = 0; i < MAX_PARTICLES; i++) {
            Particle *p = &particles[i];
            if (p->life <= 0.0f) continue;
            p->life -= dt;
            p->x += (p->vx + sinf(elapsed * 4.5f + p->phase) * 18.0f) * dt;
            p->y += p->vy * dt;
            p->vy *= (1.0f - dt * 0.45f);
        }

        /* ---- Render ---- */
        glViewport(0, 0, win_w, win_h);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);

        /* Pass 1: Liquid Glass Dock Pill */
        glUseProgram(rs.prog_glass);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, rs.tex_wall);
        glUniform1i(glGetUniformLocation(rs.prog_glass, "u_wallpaper"), 0);
        glUniform2f(glGetUniformLocation(rs.prog_glass, "u_win_origin"), (float)win_x, (float)win_y);
        glUniform2f(glGetUniformLocation(rs.prog_glass, "u_screen_size"), (float)screen_w, (float)screen_h);
        glUniform4f(glGetUniformLocation(rs.prog_glass, "u_pill"), draw_cx, draw_cy, cur_pill_w * 0.5f, cur_pill_h * 0.5f);
        glUniform1f(glGetUniformLocation(rs.prog_glass, "u_pill_radius"), pill_radius);
        glUniform1f(glGetUniformLocation(rs.prog_glass, "u_time"), elapsed);
        glUniform2f(glGetUniformLocation(rs.prog_glass, "u_cursor"), smooth_cx, smooth_cy);
        glUniform1f(glGetUniformLocation(rs.prog_glass, "u_cursor_active"), cursor_active);
        glUniform1f(glGetUniformLocation(rs.prog_glass, "u_wave_energy"), wave_energy);
        glUniform1i(glGetUniformLocation(rs.prog_glass, "u_theme"), theme);
        draw_quad(&rs, rs.prog_glass, (float)win_w, (float)win_h, 0.0f, 0.0f, (float)win_w, (float)win_h);

        /* Optional glass divider between pinned and dynamic running apps */
        if (has_div) {
            float d_left = compute_slot_x(pinned_cnt - 1, icon_count, pinned_cnt, is_v ? draw_cy : draw_cx, step, div_gap);
            float d_right = compute_slot_x(pinned_cnt, icon_count, pinned_cnt, is_v ? draw_cy : draw_cx, step, div_gap);
            float d_mid = (d_left + d_right) * 0.5f;
            if (is_v) {
                draw_ui_panel(&rs, (float)win_w, (float)win_h,
                              draw_cx - pill_thick * 0.30f, d_mid - 1.0f, pill_thick * 0.60f, 2.0f, 1.0f,
                              1.0f, 1.0f, 1.0f, 0.28f, 1.0f, 1.0f, 1.0f, 0.45f, 0.90f);
            } else {
                draw_ui_panel(&rs, (float)win_w, (float)win_h,
                              d_mid - 1.0f, draw_cy - pill_thick * 0.30f, 2.0f, pill_thick * 0.60f, 1.0f,
                              1.0f, 1.0f, 1.0f, 0.28f, 1.0f, 1.0f, 1.0f, 0.45f, 0.90f);
            }
        }

        /* Pass 2: Squircle icons, running dots & crisp numeric pill badges */
        for (int pass = 0; pass < 2; pass++) {
            for (int i = 0; i < icon_count; i++) {
                DockIcon *ic = &icons[i];
                if ((pass == 0 && ic->dragging) || (pass == 1 && !ic->dragging)) continue;

                float slot = compute_slot_x(i, icon_count, pinned_cnt, is_v ? draw_cy : draw_cx, step, div_gap);
                float cx = is_v ? (draw_cx + ic->ox) : (slot + ic->ox);
                float cy = is_v ? (slot + ic->oy) : (draw_cy + ic->oy);
                float iw = icon_base * ic->scale * ic->sx;
                float ih = icon_base * ic->scale * ic->sy;

                glUseProgram(rs.prog_icon);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, ic->tex);
                glUniform1i(glGetUniformLocation(rs.prog_icon, "u_icon"), 0);
                glUniform1f(glGetUniformLocation(rs.prog_icon, "u_hover"), ic->hover);
                glUniform1f(glGetUniformLocation(rs.prog_icon, "u_time"), elapsed);
                glUniform1f(glGetUniformLocation(rs.prog_icon, "u_squash_wave"), ic->squash_wave);
                draw_quad(&rs, rs.prog_icon, (float)win_w, (float)win_h,
                          cx - iw * 0.5f, cy - ih * 0.5f, iw, ih);

                /* Real running indicator dot aligned to outer edge */
                if (ic->running) {
                    float dot_sz = ic->active ? 11.0f : 8.5f;
                    float dx = cx - dot_sz * 0.5f;
                    float dy = cy - dot_sz * 0.5f;
                    if (dock_pos == POS_BOTTOM) dy = draw_cy + pill_thick * 0.5f - (ic->active ? 11.5f : 10.2f);
                    else if (dock_pos == POS_TOP) dy = draw_cy - pill_thick * 0.5f + (ic->active ? 1.5f : 2.2f);
                    else if (dock_pos == POS_LEFT) dx = draw_cx - pill_thick * 0.5f + (ic->active ? 1.5f : 2.2f);
                    else dx = draw_cx + pill_thick * 0.5f - (ic->active ? 11.5f : 10.2f);
                    glUseProgram(rs.prog_dot);
                    glUniform1f(glGetUniformLocation(rs.prog_dot, "u_opacity"), ic->active ? 1.0f : 0.72f);
                    draw_quad(&rs, rs.prog_dot, (float)win_w, (float)win_h, dx, dy, dot_sz, dot_sz);
                }

                /* Crisp variable-width numeric notification badge (like 94 / 369 in ref 1) */
                if (show_badges && ic->badge > 0) {
                    char num[16];
                    snprintf(num, sizeof(num), "%d", ic->badge);
                    int len = (int)strlen(num);
                    float bh = 21.0f * ic->scale;
                    float bw = bh * (len == 1 ? 1.02f : (len == 2 ? 1.38f : 1.72f));
                    float bx = cx + iw * 0.33f;
                    float by = cy - ih * 0.34f;

                    glUseProgram(rs.prog_badge);
                    glUniform1f(glGetUniformLocation(rs.prog_badge, "u_opacity"), 0.97f);
                    glUniform1f(glGetUniformLocation(rs.prog_badge, "u_aspect"), bw / bh);
                    draw_quad(&rs, rs.prog_badge, (float)win_w, (float)win_h,
                              bx - bw * 0.5f, by - bh * 0.5f, bw, bh);

                    float th = 14.0f * ic->scale;
                    float tw = measure_text(num, th);
                    draw_text(&rs, (float)win_w, (float)win_h, num,
                              bx - tw * 0.5f - th * 0.08f, by - th * 0.52f, th,
                              0.08f, 0.10f, 0.14f, 0.96f);
                }
            }
        }

        /* Pass 3: Wavy Liquid Squircle Lens over icons */
        if (lens_op > 0.01f) {
            float stretch_norm = clampf(fabsf(lens_vx) / 30.0f, 0.0f, 1.0f);
            glUseProgram(rs.prog_lens);
            glUniform1f(glGetUniformLocation(rs.prog_lens, "u_time"), elapsed);
            glUniform1f(glGetUniformLocation(rs.prog_lens, "u_opacity"), lens_op);
            glUniform1f(glGetUniformLocation(rs.prog_lens, "u_wave_energy"), wave_energy);
            glUniform1f(glGetUniformLocation(rs.prog_lens, "u_stretch"), stretch_norm);
            draw_quad(&rs, rs.prog_lens, (float)win_w, (float)win_h,
                      lens_x - lens_w * 0.5f, lens_y - lens_h * 0.5f, lens_w, lens_h);
        }

        /* Pass 3b: Floating oxygen bubbles & ice-drop glitter particles */
        for (int i = 0; i < MAX_PARTICLES; i++) {
            Particle *p = &particles[i];
            if (p->life <= 0.0f) continue;
            float t = clampf(p->life / p->max_life, 0.0f, 1.0f);
            float alpha = sinf(t * PI_F) * ((p->kind < 0.5f) ? 0.78f : 0.90f);
            float sz = p->size * (0.65f + 0.35f * sinf(t * PI_F));
            glUseProgram(rs.prog_particle);
            glUniform1f(glGetUniformLocation(rs.prog_particle, "u_alpha"), alpha);
            glUniform1f(glGetUniformLocation(rs.prog_particle, "u_kind"), p->kind);
            draw_quad(&rs, rs.prog_particle, (float)win_w, (float)win_h,
                      p->x - sz * 0.5f, p->y - sz * 0.5f, sz, sz);
        }

        /* Pass 4: Floating Liquid Glass Tooltip above hovered icon (Light / Dark aware) */
        int is_light = (theme == 0);
        if (tooltip_op > 0.02f && last_hovered_idx >= 0 && last_hovered_idx < icon_count) {
            DockIcon *h = &icons[last_hovered_idx];
            float th = 18.0f;
            float tw = measure_text(h->title, th);
            float pad_w = 28.0f;
            float tip_w = tw + pad_w;
            float tip_h = 34.0f;
            float tip_x = 0.0f, tip_y = 0.0f;
            if (dock_pos == POS_BOTTOM) {
                tip_x = clampf(lens_x - tip_w * 0.5f, 12.0f, (float)win_w - tip_w - 12.0f);
                tip_y = draw_cy - cur_pill_h * 0.5f - tip_h - 30.0f + (1.0f - tooltip_op) * 8.0f;
            } else if (dock_pos == POS_TOP) {
                tip_x = clampf(lens_x - tip_w * 0.5f, 12.0f, (float)win_w - tip_w - 12.0f);
                tip_y = draw_cy + cur_pill_h * 0.5f + 30.0f - (1.0f - tooltip_op) * 8.0f;
            } else if (dock_pos == POS_LEFT) {
                tip_x = draw_cx + cur_pill_w * 0.5f + 30.0f - (1.0f - tooltip_op) * 8.0f;
                tip_y = clampf(lens_y - tip_h * 0.5f, 12.0f, (float)win_h - tip_h - 12.0f);
            } else {
                tip_x = draw_cx - cur_pill_w * 0.5f - tip_w - 30.0f + (1.0f - tooltip_op) * 8.0f;
                tip_y = clampf(lens_y - tip_h * 0.5f, 12.0f, (float)win_h - tip_h - 12.0f);
            }
            if (is_light) {
                draw_ui_panel(&rs, (float)win_w, (float)win_h,
                              tip_x, tip_y, tip_w, tip_h, tip_h * 0.5f,
                              0.95f, 0.97f, 1.0f, 0.78f,
                              1.0f, 1.0f, 1.0f, 0.85f, tooltip_op);
                draw_text(&rs, (float)win_w, (float)win_h, h->title,
                          tip_x + (tip_w - tw) * 0.5f - th * 0.06f, tip_y + (tip_h - th) * 0.48f, th,
                          0.09f, 0.12f, 0.17f, tooltip_op);
            } else {
                draw_ui_panel(&rs, (float)win_w, (float)win_h,
                              tip_x, tip_y, tip_w, tip_h, tip_h * 0.5f,
                              0.08f, 0.10f, 0.15f, 0.78f,
                              1.0f, 1.0f, 1.0f, 0.55f, tooltip_op);
                draw_text(&rs, (float)win_w, (float)win_h, h->title,
                          tip_x + (tip_w - tw) * 0.5f - th * 0.06f, tip_y + (tip_h - th) * 0.48f, th,
                          0.97f, 0.98f, 1.0f, tooltip_op);
            }
        }

        /* Pass 5: Right-click Liquid Glass Context Menu (Light / Dark aware) */
        if (menu.open) {
            if (is_light) {
                draw_ui_panel(&rs, (float)win_w, (float)win_h,
                              menu.x, menu.y, menu.w, menu.h, 16.0f,
                              0.95f, 0.97f, 1.0f, 0.88f,
                              1.0f, 1.0f, 1.0f, 0.90f, 1.0f);
            } else {
                draw_ui_panel(&rs, (float)win_w, (float)win_h,
                              menu.x, menu.y, menu.w, menu.h, 16.0f,
                              0.08f, 0.10f, 0.15f, 0.88f,
                              1.0f, 1.0f, 1.0f, 0.52f, 1.0f);
            }
            for (int r = 0; r < menu.count; r++) {
                float ry = menu.y + 7.0f + r * menu.row_h;
                if (r == menu.hover_row) {
                    if (is_light) {
                        draw_ui_panel(&rs, (float)win_w, (float)win_h,
                                      menu.x + 6.0f, ry + 1.0f, menu.w - 12.0f, menu.row_h - 2.0f, 9.0f,
                                      0.20f, 0.48f, 0.95f, 0.18f,
                                      0.30f, 0.55f, 0.98f, 0.40f, 1.0f);
                    } else {
                        draw_ui_panel(&rs, (float)win_w, (float)win_h,
                                      menu.x + 6.0f, ry + 1.0f, menu.w - 12.0f, menu.row_h - 2.0f, 9.0f,
                                      0.78f, 0.86f, 1.0f, 0.24f,
                                      1.0f, 1.0f, 1.0f, 0.45f, 1.0f);
                    }
                }
                if (is_light) {
                    draw_text(&rs, (float)win_w, (float)win_h, menu.labels[r],
                              menu.x + 15.0f, ry + 5.0f, 16.0f,
                              0.10f, 0.13f, 0.18f, 0.98f);
                } else {
                    draw_text(&rs, (float)win_w, (float)win_h, menu.labels[r],
                              menu.x + 15.0f, ry + 5.0f, 16.0f,
                              0.95f, 0.97f, 1.0f, 0.98f);
                }
            }
        }

        eglSwapBuffers(egl_dpy, egl_surf);
    }

    eglMakeCurrent(egl_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(egl_dpy, egl_ctx);
    eglDestroySurface(egl_dpy, egl_surf);
    eglTerminate(egl_dpy);
    XDestroyWindow(dpy, win);
    XFreeColormap(dpy, cmap);
    XCloseDisplay(dpy);
    return 0;
}
