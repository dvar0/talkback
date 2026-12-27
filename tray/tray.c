// A tray icon (org.kde.StatusNotifierItem) with a menu (com.canonical.dbusmenu), on sd-bus.
#define _GNU_SOURCE
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <systemd/sd-bus.h>
#include <time.h>

#define ITEM "/StatusNotifierItem"
#define MENU "/MenuBar"
#define ITEM_IF "org.kde.StatusNotifierItem"
#define MENU_IF "com.canonical.dbusmenu"
#define WATCHER "org.kde.StatusNotifierWatcher"
#define TRY(x) do { int r_ = (x); if (r_ < 0) return r_; } while (0)

enum { OPEN = 1, HEAR = 2, QUIT = 3, LINE_1 = 4, LINE_2 = 5, SCENE = 100, MAX_SCENES = 16 };

static sd_bus *bus;
static uint32_t ink = 0xffffff, revision = 1;
static int hearing, scene, scenes;
static char names[MAX_SCENES][64];
static int queue[16], queued;

static void clicked(int what) { if (queued < 16) queue[queued++] = what; }

// The icon: the same little microphone the window uses, drawn on a 24 point grid.

static double to_line(double x, double y, double y0, double y1) {
    double c = y < y0 ? y0 : y > y1 ? y1 : y;
    return hypot(x - 12, y - c);
}

static double to_mic(double x, double y) {
    double body = to_line(x, y, 6, 11) - 3.0;
    double arc = y > 11 ? fabs(hypot(x - 12, y - 11) - 7) : fmin(hypot(x - 5, y - 11), hypot(x - 19, y - 11));
    double stem = to_line(x, y, 18, 21);
    return fmin(body, fmin(arc, stem) - 1.1);
}

static int put_icon(sd_bus_message *m) {
    static const int sizes[] = {16, 20, 24, 32, 48};
    static uint8_t px[48 * 48 * 4];
    TRY(sd_bus_message_open_container(m, 'a', "(iiay)"));
    for (int i = 0; i < 5; i++) {
        int n = sizes[i];
        double scale = 24.0 / n;
        for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
            double d = to_mic((x + 0.5) * scale, (y + 0.5) * scale) / scale;
            double a = d < -0.5 ? 1 : d > 0.5 ? 0 : 0.5 - d;
            uint8_t *p = px + (y * n + x) * 4;
            p[0] = (uint8_t)(a * 255 + 0.5);
            p[1] = (uint8_t)(ink >> 16); p[2] = (uint8_t)(ink >> 8); p[3] = (uint8_t)ink;
        }
        TRY(sd_bus_message_open_container(m, 'r', "iiay"));
        TRY(sd_bus_message_append(m, "ii", n, n));
        TRY(sd_bus_message_append_array(m, 'y', px, (size_t)(n * n * 4)));
        TRY(sd_bus_message_close_container(m));
    }
    return sd_bus_message_close_container(m);
}

static int get_icon(sd_bus *b, const char *p, const char *i, const char *n, sd_bus_message *m, void *u, sd_bus_error *e) {
    return put_icon(m);
}
static int get_no_icon(sd_bus *b, const char *p, const char *i, const char *n, sd_bus_message *m, void *u, sd_bus_error *e) {
    return sd_bus_message_append(m, "a(iiay)", 0);
}
static int get_text(sd_bus *b, const char *p, const char *i, const char *n, sd_bus_message *m, void *u, sd_bus_error *e) {
    const char *s = !strcmp(n, "Category") ? "ApplicationStatus" : !strcmp(n, "Id") ? "talkback"
        : !strcmp(n, "Title") ? "Talkback" : !strcmp(n, "Status") ? "Active" : "";
    return sd_bus_message_append(m, "s", s);
}
static int get_window(sd_bus *b, const char *p, const char *i, const char *n, sd_bus_message *m, void *u, sd_bus_error *e) {
    return sd_bus_message_append(m, "i", 0);
}
static int get_is_menu(sd_bus *b, const char *p, const char *i, const char *n, sd_bus_message *m, void *u, sd_bus_error *e) {
    return sd_bus_message_append(m, "b", 0);
}
static int get_menu(sd_bus *b, const char *p, const char *i, const char *n, sd_bus_message *m, void *u, sd_bus_error *e) {
    return sd_bus_message_append(m, "o", MENU);
}
static int get_tip(sd_bus *b, const char *p, const char *i, const char *n, sd_bus_message *m, void *u, sd_bus_error *e) {
    char t[128];
    snprintf(t, sizeof t, "On. %s", scene >= 0 && scene < scenes ? names[scene] : "");
    TRY(sd_bus_message_open_container(m, 'r', "sa(iiay)ss"));
    TRY(sd_bus_message_append(m, "s", ""));
    TRY(sd_bus_message_append(m, "a(iiay)", 0));
    TRY(sd_bus_message_append(m, "ss", "Talkback", t));
    return sd_bus_message_close_container(m);
}

static int on_activate(sd_bus_message *m, void *u, sd_bus_error *e) {
    clicked(OPEN);
    return sd_bus_reply_method_return(m, "");
}
static int on_ignore(sd_bus_message *m, void *u, sd_bus_error *e) { return sd_bus_reply_method_return(m, ""); }

static const sd_bus_vtable item[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("Category", "s", get_text, 0, 0), SD_BUS_PROPERTY("Id", "s", get_text, 0, 0),
    SD_BUS_PROPERTY("Title", "s", get_text, 0, 0), SD_BUS_PROPERTY("Status", "s", get_text, 0, 0),
    SD_BUS_PROPERTY("WindowId", "i", get_window, 0, 0),
    SD_BUS_PROPERTY("IconThemePath", "s", get_text, 0, 0),
    SD_BUS_PROPERTY("IconName", "s", get_text, 0, 0), SD_BUS_PROPERTY("IconPixmap", "a(iiay)", get_icon, 0, 0),
    SD_BUS_PROPERTY("OverlayIconName", "s", get_text, 0, 0), SD_BUS_PROPERTY("OverlayIconPixmap", "a(iiay)", get_no_icon, 0, 0),
    SD_BUS_PROPERTY("AttentionIconName", "s", get_text, 0, 0), SD_BUS_PROPERTY("AttentionIconPixmap", "a(iiay)", get_no_icon, 0, 0),
    SD_BUS_PROPERTY("AttentionMovieName", "s", get_text, 0, 0),
    SD_BUS_PROPERTY("ToolTip", "(sa(iiay)ss)", get_tip, 0, 0),
    SD_BUS_PROPERTY("ItemIsMenu", "b", get_is_menu, 0, 0), SD_BUS_PROPERTY("Menu", "o", get_menu, 0, 0),
    SD_BUS_METHOD("Activate", "ii", "", on_activate, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("SecondaryActivate", "ii", "", on_activate, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("ContextMenu", "ii", "", on_ignore, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("Scroll", "is", "", on_ignore, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_SIGNAL("NewIcon", "", 0), SD_BUS_SIGNAL("NewToolTip", "", 0), SD_BUS_SIGNAL("NewTitle", "", 0),
    SD_BUS_SIGNAL("NewStatus", "s", 0),
    SD_BUS_VTABLE_END
};

// The menu.

static int is_line(int id) { return id == LINE_1 || id == LINE_2; }
static int exists(int id) { return id == 0 || (id >= OPEN && id <= LINE_2) || (id >= SCENE && id < SCENE + scenes); }

static int put_props(sd_bus_message *m, int id) {
    TRY(sd_bus_message_open_container(m, 'a', "{sv}"));
    if (id == 0) TRY(sd_bus_message_append(m, "{sv}", "children-display", "s", "submenu"));
    else if (is_line(id)) TRY(sd_bus_message_append(m, "{sv}", "type", "s", "separator"));
    else {
        const char *label = id == OPEN ? "Open" : id == HEAR ? "Hear myself" : id == QUIT ? "Quit and turn mic off" : names[id - SCENE];
        TRY(sd_bus_message_append(m, "{sv}", "label", "s", label));
        TRY(sd_bus_message_append(m, "{sv}", "enabled", "b", 1));
        TRY(sd_bus_message_append(m, "{sv}", "visible", "b", 1));
        if (id == HEAR || id >= SCENE) {
            TRY(sd_bus_message_append(m, "{sv}", "toggle-type", "s", id == HEAR ? "checkmark" : "radio"));
            TRY(sd_bus_message_append(m, "{sv}", "toggle-state", "i", id == HEAR ? hearing : id - SCENE == scene));
        }
    }
    return sd_bus_message_close_container(m);
}

static int put_node(sd_bus_message *m, int id, int depth) {
    TRY(sd_bus_message_open_container(m, 'r', "ia{sv}av"));
    TRY(sd_bus_message_append(m, "i", id));
    TRY(put_props(m, id));
    TRY(sd_bus_message_open_container(m, 'a', "v"));
    if (id == 0 && depth != 0) {
        int list[8 + MAX_SCENES], n = 0;
        list[n++] = OPEN; list[n++] = HEAR; list[n++] = LINE_1;
        for (int i = 0; i < scenes; i++) list[n++] = SCENE + i;
        list[n++] = LINE_2; list[n++] = QUIT;
        for (int i = 0; i < n; i++) {
            TRY(sd_bus_message_open_container(m, 'v', "(ia{sv}av)"));
            TRY(put_node(m, list[i], 0));
            TRY(sd_bus_message_close_container(m));
        }
    }
    TRY(sd_bus_message_close_container(m));
    return sd_bus_message_close_container(m);
}

static int no_such(sd_bus_error *e) { return sd_bus_error_set_const(e, "org.freedesktop.DBus.Error.InvalidArgs", "no such item"); }

static int send_reply(sd_bus_message *reply, int r) {
    if (r >= 0) r = sd_bus_send(NULL, reply, NULL);
    sd_bus_message_unref(reply);
    return r;
}

static int layout(sd_bus_message *reply, int id, int depth) {
    TRY(sd_bus_message_append(reply, "u", revision));
    return put_node(reply, id, depth);
}

static int on_layout(sd_bus_message *m, void *u, sd_bus_error *e) {
    int id, depth;
    TRY(sd_bus_message_read(m, "ii", &id, &depth));
    if (!exists(id)) return no_such(e);
    sd_bus_message *reply = NULL;
    TRY(sd_bus_message_new_method_return(m, &reply));
    return send_reply(reply, layout(reply, id, depth));
}

static int one_group(sd_bus_message *reply, int id) {
    TRY(sd_bus_message_open_container(reply, 'r', "ia{sv}"));
    TRY(sd_bus_message_append(reply, "i", id));
    TRY(put_props(reply, id));
    return sd_bus_message_close_container(reply);
}

static int groups(sd_bus_message *reply, const int32_t *ids, size_t n) {
    TRY(sd_bus_message_open_container(reply, 'a', "(ia{sv})"));
    if (n == 0) { for (int id = 0; id < SCENE + scenes; id++) if (exists(id)) TRY(one_group(reply, id)); }
    else for (size_t i = 0; i < n; i++) if (exists(ids[i])) TRY(one_group(reply, ids[i]));
    return sd_bus_message_close_container(reply);
}

static int on_groups(sd_bus_message *m, void *u, sd_bus_error *e) {
    const void *ids;
    size_t bytes;
    TRY(sd_bus_message_read_array(m, 'i', &ids, &bytes));
    sd_bus_message *reply = NULL;
    TRY(sd_bus_message_new_method_return(m, &reply));
    return send_reply(reply, groups(reply, ids, bytes / 4));
}

static int on_property(sd_bus_message *m, void *u, sd_bus_error *e) {
    int id;
    const char *name;
    TRY(sd_bus_message_read(m, "is", &id, &name));
    if (!exists(id)) return no_such(e);
    if (!strcmp(name, "toggle-state")) return sd_bus_reply_method_return(m, "v", "i", id == HEAR ? hearing : id - SCENE == scene);
    return sd_bus_reply_method_return(m, "v", "s", "");
}

static void event(int id, const char *kind) { if (!strcmp(kind, "clicked") && id != 0 && !is_line(id) && exists(id)) clicked(id); }

static int on_event(sd_bus_message *m, void *u, sd_bus_error *e) {
    int id;
    const char *kind;
    TRY(sd_bus_message_read(m, "is", &id, &kind));
    event(id, kind);
    return sd_bus_reply_method_return(m, "");
}

static int on_events(sd_bus_message *m, void *u, sd_bus_error *e) {
    TRY(sd_bus_message_enter_container(m, 'a', "(isvu)"));
    int r;
    while ((r = sd_bus_message_enter_container(m, 'r', "isvu")) > 0) {
        int id;
        const char *kind;
        uint32_t when;
        TRY(sd_bus_message_read(m, "is", &id, &kind));
        TRY(sd_bus_message_skip(m, "v"));
        TRY(sd_bus_message_read(m, "u", &when));
        TRY(sd_bus_message_exit_container(m));
        event(id, kind);
    }
    if (r < 0) return r;
    return sd_bus_reply_method_return(m, "ai", 0);
}

static int on_show(sd_bus_message *m, void *u, sd_bus_error *e) { return sd_bus_reply_method_return(m, "b", 0); }
static int on_shows(sd_bus_message *m, void *u, sd_bus_error *e) { return sd_bus_reply_method_return(m, "aiai", 0, 0); }

static int get_version(sd_bus *b, const char *p, const char *i, const char *n, sd_bus_message *m, void *u, sd_bus_error *e) {
    return sd_bus_message_append(m, "u", 3);
}
static int get_menu_text(sd_bus *b, const char *p, const char *i, const char *n, sd_bus_message *m, void *u, sd_bus_error *e) {
    return sd_bus_message_append(m, "s", !strcmp(n, "Status") ? "normal" : "ltr");
}
static int get_paths(sd_bus *b, const char *p, const char *i, const char *n, sd_bus_message *m, void *u, sd_bus_error *e) {
    return sd_bus_message_append(m, "as", 0);
}

static const sd_bus_vtable menu[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("Version", "u", get_version, 0, 0), SD_BUS_PROPERTY("Status", "s", get_menu_text, 0, 0),
    SD_BUS_PROPERTY("TextDirection", "s", get_menu_text, 0, 0), SD_BUS_PROPERTY("IconThemePath", "as", get_paths, 0, 0),
    SD_BUS_METHOD("GetLayout", "iias", "u(ia{sv}av)", on_layout, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("GetGroupProperties", "aias", "a(ia{sv})", on_groups, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("GetProperty", "is", "v", on_property, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("Event", "isvu", "", on_event, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("EventGroup", "a(isvu)", "ai", on_events, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("AboutToShow", "i", "b", on_show, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_METHOD("AboutToShowGroup", "ai", "aiai", on_shows, SD_BUS_VTABLE_UNPRIVILEGED),
    SD_BUS_SIGNAL("LayoutUpdated", "ui", 0), SD_BUS_SIGNAL("ItemsPropertiesUpdated", "a(ia{sv})a(ias)", 0),
    SD_BUS_SIGNAL("ItemActivationRequested", "iu", 0),
    SD_BUS_VTABLE_END
};

// Telling the desktop we are here, now and whenever its tray restarts.

static int ignore_reply(sd_bus_message *m, void *u, sd_bus_error *e) { return 0; }

static void hello(void) {
    const char *me = NULL;
    if (sd_bus_get_unique_name(bus, &me) < 0) return;
    sd_bus_call_method_async(bus, NULL, WATCHER, "/StatusNotifierWatcher", WATCHER, "RegisterStatusNotifierItem", ignore_reply, NULL, "s", me);
}

static int on_owner(sd_bus_message *m, void *u, sd_bus_error *e) {
    const char *name, *was, *now;
    TRY(sd_bus_message_read(m, "sss", &name, &was, &now));
    if (*now) hello();
    return 0;
}

int talkback_tray_open(void) {
    TRY(sd_bus_open_user(&bus));
    TRY(sd_bus_add_object_vtable(bus, NULL, ITEM, ITEM_IF, item, NULL));
    TRY(sd_bus_add_object_vtable(bus, NULL, MENU, MENU_IF, menu, NULL));
    TRY(sd_bus_add_match(bus, NULL, "type='signal',sender='org.freedesktop.DBus',path='/org/freedesktop/DBus',"
        "interface='org.freedesktop.DBus',member='NameOwnerChanged',arg0='" WATCHER "'", on_owner, NULL));
    hello();
    return 0;
}

void talkback_tray_show(uint32_t new_ink, uint32_t new_hearing, uint32_t new_scene, const uint8_t *text, size_t len) {
    int inked = ink != new_ink, moved = hearing != (int)new_hearing || scene != (int)new_scene;
    ink = new_ink; hearing = (int)new_hearing; scene = (int)new_scene;
    scenes = 0;
    size_t from = 0;
    for (size_t i = 0; i < len && scenes < MAX_SCENES; i++) if (text[i] == '\n') {
        size_t n = i - from < 63 ? i - from : 63;
        memcpy(names[scenes], text + from, n);
        names[scenes++][n] = 0;
        from = i + 1;
    }
    if (!bus) return;
    if (inked) sd_bus_emit_signal(bus, ITEM, ITEM_IF, "NewIcon", "");
    if (moved) {
        sd_bus_emit_signal(bus, ITEM, ITEM_IF, "NewToolTip", "");
        sd_bus_emit_signal(bus, MENU, MENU_IF, "LayoutUpdated", "ui", ++revision, 0);
    }
}

static uint64_t now_us(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}

int talkback_tray_wait(uint32_t ms) {
    uint64_t until = now_us() + ms * 1000ull;
    for (;;) {
        int r;
        while ((r = sd_bus_process(bus, NULL)) > 0) {}
        if (r < 0) return -1;
        if (queued) {
            int first = queue[0];
            memmove(queue, queue + 1, (size_t)--queued * sizeof queue[0]);
            return first;
        }
        uint64_t now = now_us();
        if (now >= until) return 0;
        r = sd_bus_wait(bus, until - now);
        if (r < 0 && r != -EINTR) return -1;
    }
}
