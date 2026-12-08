/*
 * Kindle Voyage GTK2 / WebKitGTK1 host. Uses only system shared libraries.
 * The WebView has no exported native objects; scripts injected by this process
 * are limited to manipulating the official site's DOM.
 */
#define _GNU_SOURCE
#define _DARWIN_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <pthread.h>
#include <spawn.h>
#include <sys/wait.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "fsr_input.h"
#include "frontlight_async.h"
#include "battery.h"
#include "resource_diagnostics.h"

#define SITE_URL "https://ink.weread.qq.com/"
#define INK_HOST "ink.weread.qq.com"
#define READER_HOST "weread.qq.com"
#define APP_TITLE "L:A_N:application_ID:com.github.wereadvoyage.reader_PC:N_O:U"
#define APP_TITLE_WT_OFF APP_TITLE "_WT:false_WTPB:false_WTNB:false"
#define APP_TITLE_WT_ON APP_TITLE "_WT:true_WTPB:true_WTNB:true"
#define MENU_STATUS_HEIGHT 96
#define MENU_MAIN_HEIGHT 136
#define MENU_FOOTER_HEIGHT 112
#define BRIGHTNESS_HEADER_HEIGHT 96
#define BRIGHTNESS_NUMBER_HEIGHT 216
#define BRIGHTNESS_TRACK_HEIGHT 152
#define BRIGHTNESS_GAP_HEIGHT 32
#define BRIGHTNESS_FOOTER_HEIGHT 112
#define BRIGHTNESS_BOTTOM_HEIGHT 4
#define BRIGHTNESS_PANEL_HEIGHT 612
#define HANDLE_WIDTH 96
#define HANDLE_HEIGHT 96
#define HOTSPOT_HOLD_MS 450
#define HOTSPOT_DRAG_PIXELS 18
#define ERROR_BUTTON_HEIGHT 120
#define MAX_SCRIPT_BYTES (256 * 1024)
#define LOAD_TIMEOUT_US (INT64_C(60) * 1000 * 1000)
#define EXIT_TLS_UNAVAILABLE 3
#define EXIT_COMPAT_WINDOW 75

/* GTK2 and GLib's stable, public C ABI; widgets are opaque except for the
 * GTypeInstance class pointer and GdkEventKey fields needed by this host. */
typedef void Widget;
typedef void Object;
typedef void Event;
typedef unsigned long Type;
typedef unsigned int UInt;
typedef int Bool;
typedef void (*Callback)(void);
typedef struct { void *g_class; } TypeInstance;
typedef struct {
    uint32_t domain;
    int code;
    char *message;
} GError;
typedef struct {
    int type;
    void *window;
    signed char send_event;
    uint32_t time;
    unsigned int state;
    unsigned int keyval;
} KeyEvent;
typedef struct {
    int type;
    void *window;
    signed char send_event;
    uint32_t time;
    double x, y;
} PointerEvent;
typedef struct {
    PointerEvent pointer;
    double *axes;
    unsigned int state;
    unsigned int button;
} ButtonEvent;
typedef struct {
    int x, y, width, height;
} Allocation;
typedef struct {
    int width, height;
} Requisition;
typedef struct {
    int type;
    void *window;
    signed char send_event;
    Allocation area;
    void *region;
    int count;
} ExposeEvent;
typedef struct {
    uint32_t pixel;
    uint16_t red, green, blue;
} GdkColor;

enum {
    GTK_WINDOW_TOPLEVEL = 0,
    GTK_RELIEF_NONE = 2,
    GTK_STATE_NORMAL = 0,
    GTK_STATE_ACTIVE = 1,
    GTK_STATE_INSENSITIVE = 4,
    PANGO_SCALE = 1024,
    PANGO_WEIGHT_NORMAL = 400,
    PANGO_WEIGHT_BOLD = 700,
    PANGO_ALIGN_CENTER = 1,
    PANGO_WRAP_CHAR = 1,
    GDK_BUTTON_PRESS = 4,
    GDK_BUTTON_RELEASE = 7,
    GDK_POINTER_MOTION_MASK = 1 << 2,
    GDK_BUTTON_PRESS_MASK = 1 << 8,
    GDK_BUTTON_RELEASE_MASK = 1 << 9,
    GDK_PAGE_UP = 0xff55,
    GDK_PAGE_DOWN = 0xff56,
    WEBKIT_NAVIGATION_LINK_CLICKED = 0,
    WEBKIT_NAVIGATION_FORM_SUBMITTED = 1,
    WEBKIT_NAVIGATION_BACK_FORWARD = 2,
    WEBKIT_NAVIGATION_FORM_RESUBMITTED = 4,
    WEBKIT_NAVIGATION_OTHER = 5,
    WEBKIT_LOAD_FIRST_VISUALLY_NON_EMPTY_LAYOUT = 3,
    WEBKIT_NETWORK_ERROR_CANCELLED = 302,
    WEBKIT_POLICY_ERROR_FRAME_LOAD_INTERRUPTED_BY_POLICY_CHANGE = 102
};

#define API_LIST(F) \
    F(Bool, gtk_init_check, (int *, char ***)) \
    F(void, gtk_main, (void)) \
    F(void, gtk_main_quit, (void)) \
    F(Widget *, gtk_window_new, (int)) \
    F(void, gtk_window_set_title, (Widget *, const char *)) \
    F(void, gtk_window_set_decorated, (Widget *, Bool)) \
    F(void, gtk_window_set_default_size, (Widget *, int, int)) \
    F(void, gtk_window_fullscreen, (Widget *)) \
    F(void, gtk_window_present, (Widget *)) \
    F(void, gtk_container_add, (Widget *, Widget *)) \
    F(void, gtk_container_set_border_width, (Widget *, UInt)) \
    F(Widget *, gtk_alignment_new, (float, float, float, float)) \
    F(void, gtk_alignment_set_padding, (Widget *, UInt, UInt, UInt, UInt)) \
    F(Widget *, gtk_scrolled_window_new, (void *, void *)) \
    F(void, gtk_scrolled_window_set_policy, (Widget *, int, int)) \
    F(void, gtk_scrolled_window_set_shadow_type, (Widget *, int)) \
    F(void, gtk_scrolled_window_add_with_viewport, (Widget *, Widget *)) \
    F(void, gtk_viewport_set_shadow_type, (Widget *, int)) \
    F(Widget *, gtk_hbox_new, (Bool, int)) \
    F(Widget *, gtk_vbox_new, (Bool, int)) \
    F(Widget *, gtk_label_new, (const char *)) \
    F(void, gtk_label_set_line_wrap, (Widget *, Bool)) \
    F(void, gtk_label_set_justify, (Widget *, int)) \
    F(void, gtk_label_set_markup, (Widget *, const char *)) \
    F(void, gtk_label_set_text, (Widget *, const char *)) \
    F(const char *, gtk_label_get_text, (Widget *)) \
    F(void, gtk_misc_set_padding, (Widget *, int, int)) \
    F(void, gtk_misc_set_alignment, (Widget *, float, float)) \
    F(void, gtk_box_pack_start, (Widget *, Widget *, Bool, Bool, UInt)) \
    F(Widget *, gtk_button_new_with_label, (const char *)) \
    F(void, gtk_button_set_label, (Widget *, const char *)) \
    F(Widget *, gtk_bin_get_child, (Widget *)) \
    F(int, gtk_widget_get_state, (Widget *)) \
    F(Bool, gtk_widget_has_focus, (Widget *)) \
    F(void, gtk_widget_modify_bg, (Widget *, int, const GdkColor *)) \
    F(void, gtk_widget_modify_fg, (Widget *, int, const GdkColor *)) \
    F(void, gtk_widget_modify_font, (Widget *, const void *)) \
    F(void *, gtk_widget_create_pango_layout, (Widget *, const char *)) \
    F(void *, pango_font_description_from_string, (const char *)) \
    F(void, pango_font_description_set_absolute_size, (void *, double)) \
    F(void, pango_font_description_set_weight, (void *, int)) \
    F(void, pango_font_description_free, (void *)) \
    F(void, pango_layout_set_font_description, (void *, const void *)) \
    F(void, pango_layout_set_width, (void *, int)) \
    F(void, pango_layout_set_alignment, (void *, int)) \
    F(void, pango_layout_set_wrap, (void *, int)) \
    F(void, pango_layout_get_pixel_size, (void *, int *, int *)) \
    F(void, gtk_widget_get_allocation, (Widget *, Allocation *)) \
    F(void, gtk_widget_size_request, (Widget *, Requisition *)) \
    F(Widget *, gtk_drawing_area_new, (void)) \
    F(void, gtk_widget_queue_draw, (Widget *)) \
    F(void *, gdk_gc_new, (void *)) \
    F(void, gdk_gc_set_rgb_fg_color, (void *, const GdkColor *)) \
    F(void, gdk_gc_set_clip_rectangle, (void *, const Allocation *)) \
    F(void, gdk_draw_rectangle, (void *, void *, Bool, int, int, int, int)) \
    F(void, gdk_draw_layout, (void *, void *, int, int, void *)) \
    F(void, gtk_button_set_relief, (Widget *, int)) \
    F(Widget *, gtk_fixed_new, (void)) \
    F(void, gtk_fixed_put, (Widget *, Widget *, int, int)) \
    F(void, gtk_fixed_move, (Widget *, Widget *, int, int)) \
    F(Widget *, gtk_layout_new, (void *, void *)) \
    F(void, gtk_layout_put, (Widget *, Widget *, int, int)) \
    F(void, gtk_layout_move, (Widget *, Widget *, int, int)) \
    F(void, gtk_layout_set_size, (Widget *, UInt, UInt)) \
    F(Widget *, gtk_event_box_new, (void)) \
    F(void, gtk_event_box_set_visible_window, (Widget *, Bool)) \
    F(void, gtk_event_box_set_above_child, (Widget *, Bool)) \
    F(void, gtk_widget_set_size_request, (Widget *, int, int)) \
    F(void, gtk_widget_set_sensitive, (Widget *, Bool)) \
    F(void, gtk_widget_add_events, (Widget *, int)) \
    F(void, gtk_widget_show_all, (Widget *)) \
    F(void, gtk_widget_show, (Widget *)) \
    F(void, gtk_widget_hide, (Widget *)) \
    F(void, gtk_widget_destroy, (Widget *)) \
    F(void, gtk_widget_grab_focus, (Widget *)) \
    F(void *, gtk_widget_get_window, (Widget *)) \
    F(Bool, gtk_widget_event, (Widget *, Event *)) \
    F(void, gdk_window_raise, (void *)) \
    F(int, gdk_window_get_origin, (void *, int *, int *)) \
    F(Bool, gdk_event_get_root_coords, (Event *, double *, double *)) \
    F(Event *, gdk_event_copy, (Event *)) \
    F(void, gdk_event_free, (Event *)) \
    F(void *, gdk_screen_get_default, (void)) \
    F(int, gdk_screen_get_width, (void *)) \
    F(int, gdk_screen_get_height, (void *)) \
    F(unsigned long, g_signal_connect_data, (void *, const char *, Callback, void *, void *, int)) \
    F(UInt, g_timeout_add, (UInt, Bool (*)(void *), void *)) \
    F(Bool, g_source_remove, (UInt)) \
    F(int64_t, g_get_monotonic_time, (void)) \
    F(void *, g_object_class_find_property, (void *, const char *)) \
    F(UInt, g_signal_lookup, (const char *, Type)) \
    F(Type, webkit_web_view_get_type, (void)) \
    F(void, g_object_set, (void *, const char *, ...)) \
    F(void, g_object_get, (void *, const char *, ...)) \
    F(void *, g_object_ref, (void *)) \
    F(void, g_object_unref, (void *)) \
    F(void *, g_object_get_data, (void *, const char *)) \
    F(void, g_object_set_data_full, (void *, const char *, void *, void (*)(void *))) \
    F(void, g_free, (void *)) \
    F(Widget *, webkit_web_view_new, (void)) \
    F(void, webkit_web_view_load_uri, (Widget *, const char *)) \
    F(void, webkit_web_view_reload_bypass_cache, (Widget *)) \
    F(void, webkit_web_view_stop_loading, (Widget *)) \
    F(UInt, webkit_network_error_quark, (void)) \
    F(UInt, webkit_policy_error_quark, (void)) \
    F(const char *, webkit_web_view_get_uri, (Widget *)) \
    F(int, webkit_web_view_get_load_status, (Widget *)) \
    F(void *, webkit_web_view_get_main_frame, (Widget *)) \
    F(void *, webkit_web_view_get_settings, (Widget *)) \
    F(void, webkit_web_view_execute_script, (Widget *, const char *)) \
    F(void *, webkit_web_frame_get_global_context, (void *)) \
    F(void *, JSStringCreateWithUTF8CString, (const char *)) \
    F(void, JSStringRelease, (void *)) \
    F(void *, JSEvaluateScript, (void *, void *, void *, void *, int, void **)) \
    F(bool, JSValueIsBoolean, (void *, void *)) \
    F(bool, JSValueToBoolean, (void *, void *)) \
    F(int, webkit_web_navigation_action_get_reason, (void *)) \
    F(const char *, webkit_web_frame_get_uri, (void *)) \
    F(void, webkit_web_policy_decision_ignore, (void *)) \
    F(void, webkit_web_policy_decision_use, (void *)) \
    F(const char *, webkit_network_request_get_uri, (void *)) \
    F(void, webkit_network_request_set_uri, (void *, const char *)) \
    F(void *, webkit_get_default_session, (void)) \
    F(void, soup_session_abort, (void *)) \
    F(Type, soup_cookie_jar_get_type, (void)) \
    F(void *, soup_cookie_jar_text_new, (const char *, Bool)) \
    F(void, soup_session_remove_feature_by_type, (void *, Type)) \
    F(void, soup_session_add_feature, (void *, void *)) \
    F(void *, soup_session_get_feature, (void *, Type))

#define DECLARE(ret, name, params) ret (*name) params;
static struct {
    API_LIST(DECLARE)
    bool (*JSValueIsNumber)(void *, void *);
    double (*JSValueToNumber)(void *, void *, void **);
} api;
#undef DECLARE

#define CONNECT(object, signal, callback, data) \
    api.g_signal_connect_data((object), (signal), (Callback)(callback), (data), NULL, 0)

static bool load_system_libraries(void)
{
    const char *const libraries[][3] = {
        {"libglib-2.0.so.0", NULL},
        {"libgobject-2.0.so.0", NULL},
        {"libgdk-x11-2.0.so.0", NULL},
        {"libgtk-x11-2.0.so.0", NULL},
        {"libsoup-2.4.so.1", "libsoup-2.4.so.0", NULL},
        {"libwebkitgtk-1.0.so.0", "libwebkit-1.0.so.2", NULL}
    };
    for (size_t i = 0; i < sizeof(libraries) / sizeof(libraries[0]); ++i) {
        void *handle = NULL;
        for (size_t j = 0; libraries[i][j]; ++j) {
            handle = dlopen(libraries[i][j], RTLD_NOW | RTLD_GLOBAL);
            if (handle) break;
        }
        if (!handle) {
            fprintf(stderr, "weread-host: system library unavailable: %s\n", libraries[i][0]);
            return false;
        }
    }

#define LOAD(ret, name, params) \
    api.name = (__typeof__(api.name)) dlsym(RTLD_DEFAULT, #name); \
    if (!api.name) { \
        fprintf(stderr, "weread-host: required system API unavailable: %s\n", #name); \
        return false; \
    }
    API_LIST(LOAD)
#undef LOAD
    /* Optional diagnostic-only API. The normal reader can still operate on
     * a build without these JavaScriptCore number conversions. */
    api.JSValueIsNumber = (__typeof__(api.JSValueIsNumber))
        dlsym(RTLD_DEFAULT, "JSValueIsNumber");
    api.JSValueToNumber = (__typeof__(api.JSValueToNumber))
        dlsym(RTLD_DEFAULT, "JSValueToNumber");
    return true;
}

static int ui_px(int width, int base, int minimum)
{
    int value = (int)(((int64_t)width * base + 540) / 1080);
    return value > minimum ? value : minimum;
}

static GdkColor ui_gray(unsigned gray)
{
    uint16_t value = (uint16_t)(gray * 257U);
    return (GdkColor){0, value, value, value};
}

static void style_surface(Widget *widget, unsigned gray)
{
    GdkColor color = ui_gray(gray);
    for (int state = GTK_STATE_NORMAL; state <= GTK_STATE_INSENSITIVE; ++state)
        api.gtk_widget_modify_bg(widget, state, &color);
}

static const char label_font_key[] = "weread-label-font";

static void style_label(Widget *label, int font_pixels, bool bold, unsigned gray)
{
    if (!label) return;
    void *font = api.pango_font_description_from_string("Sans");
    if (font) {
        api.pango_font_description_set_absolute_size(font, (double)font_pixels * PANGO_SCALE);
        api.pango_font_description_set_weight(font, bold ? PANGO_WEIGHT_BOLD : PANGO_WEIGHT_NORMAL);
        api.gtk_widget_modify_font(label, font);
        api.g_object_set_data_full(label, label_font_key, font, api.pango_font_description_free);
    }
    GdkColor normal = ui_gray(gray), disabled = ui_gray(153);
    for (int state = GTK_STATE_NORMAL; state <= GTK_STATE_INSENSITIVE; ++state)
        api.gtk_widget_modify_fg(label, state, state == GTK_STATE_INSENSITIVE ? &disabled : &normal);
}

static void *ui_text_layout(Widget *widget, const char *text, int wrap_width)
{
    void *layout = api.gtk_widget_create_pango_layout(widget, text);
    void *font = api.g_object_get_data(widget, label_font_key);
    if (layout && font) api.pango_layout_set_font_description(layout, font);
    if (layout && wrap_width > 0) {
        api.pango_layout_set_width(layout, wrap_width * PANGO_SCALE);
        api.pango_layout_set_wrap(layout, PANGO_WRAP_CHAR);
        api.pango_layout_set_alignment(layout, PANGO_ALIGN_CENTER);
    }
    return layout;
}

static Requisition ui_measure_text(Widget *widget, const char *text, int wrap_width)
{
    Requisition measured = {0};
    void *layout = ui_text_layout(widget, text, wrap_width);
    if (layout) {
        api.pango_layout_get_pixel_size(layout, &measured.width, &measured.height);
        api.g_object_unref(layout);
    }
    return measured;
}

static void ui_fill_rectangle(void *window, void *gc, unsigned gray, Allocation rect)
{
    if (rect.width <= 0 || rect.height <= 0) return;
    GdkColor color = ui_gray(gray);
    api.gdk_gc_set_rgb_fg_color(gc, &color);
    api.gdk_draw_rectangle(window, gc, 1, rect.x, rect.y, rect.width, rect.height);
}

typedef struct {
    int font_pixels, border_width;
    int left, top, right, bottom;
    unsigned border_edges;
    bool bold;
    unsigned foreground, background;
} ButtonAppearance;

static const char button_appearance_key[] = "weread-button-appearance";

enum { UI_BORDER_LEFT = 1, UI_BORDER_TOP = 2, UI_BORDER_RIGHT = 4, UI_BORDER_BOTTOM = 8,
       UI_BORDER_ALL = 15 };

static void ui_draw_edges(void *window, void *gc, unsigned gray, Allocation face,
                          int border, unsigned edges)
{
    if (edges & UI_BORDER_LEFT)
        ui_fill_rectangle(window, gc, gray, (Allocation){face.x, face.y, border, face.height});
    if (edges & UI_BORDER_TOP)
        ui_fill_rectangle(window, gc, gray, (Allocation){face.x, face.y, face.width, border});
    if (edges & UI_BORDER_RIGHT)
        ui_fill_rectangle(window, gc, gray, (Allocation){face.x + face.width - border, face.y, border, face.height});
    if (edges & UI_BORDER_BOTTOM)
        ui_fill_rectangle(window, gc, gray, (Allocation){face.x, face.y + face.height - border, face.width, border});
}

/* Retain GtkButton input handling, and paint the face in the same grayscale
 * on all GTK themes. This also keeps the visible frame smaller than the hit
 * area when required. */
static Bool on_flat_button_expose(Widget *widget, ExposeEvent *event, void *data)
{
    ButtonAppearance *appearance = data;
    void *window = api.gtk_widget_get_window(widget);
    Widget *label = api.gtk_bin_get_child(widget);
    if (!window || !label) return 0;
    void *gc = api.gdk_gc_new(window);
    if (!gc) return 0;
    if (event) api.gdk_gc_set_clip_rectangle(gc, &event->area);
    Allocation bounds;
    api.gtk_widget_get_allocation(widget, &bounds);
    int state = api.gtk_widget_get_state(widget);
    bool active = state == GTK_STATE_ACTIVE;
    unsigned background = active ? (appearance->background == 0 ? 255 : 0) : appearance->background;
    unsigned foreground = active ? (background == 0 ? 255 : 0) :
        state == GTK_STATE_INSENSITIVE ? 153 : appearance->foreground;
    Allocation face = {bounds.x + appearance->left, bounds.y + appearance->top,
        bounds.width - appearance->left - appearance->right,
        bounds.height - appearance->top - appearance->bottom};
    ui_fill_rectangle(window, gc, active ? background : 255, bounds);
    ui_fill_rectangle(window, gc, background, face);
    if (appearance->border_width > 0)
        ui_draw_edges(window, gc, state == GTK_STATE_INSENSITIVE ? 153 : 0, face,
                      appearance->border_width, appearance->border_edges);
    if (!active && state != GTK_STATE_INSENSITIVE && api.gtk_widget_has_focus(widget))
        ui_draw_edges(window, gc, background == 0 ? 255 : 85,
                      (Allocation){face.x + 4, face.y + 4, face.width - 8, face.height - 8},
                      1, UI_BORDER_ALL);
    int padding = appearance->font_pixels / 3;
    int text_width = face.width - 2 * padding;
    if (text_width > 0) {
        void *layout = ui_text_layout(label, api.gtk_label_get_text(label), text_width);
        if (layout) {
            int text_height = 0;
            api.pango_layout_get_pixel_size(layout, NULL, &text_height);
            GdkColor ink = ui_gray(foreground);
            api.gdk_gc_set_rgb_fg_color(gc, &ink);
            api.gdk_draw_layout(window, gc, face.x + padding,
                face.y + (face.height - text_height) / 2, layout);
            api.g_object_unref(layout);
        }
    }
    api.g_object_unref(gc);
    return 1;
}

static void style_button(Widget *button, int font_pixels, bool bold,
                         unsigned foreground, unsigned background, int border_width)
{
    api.gtk_button_set_relief(button, GTK_RELIEF_NONE);
    style_label(api.gtk_bin_get_child(button), font_pixels, bold, foreground);
    ButtonAppearance *appearance = api.g_object_get_data(button, button_appearance_key);
    if (!appearance) {
        appearance = calloc(1, sizeof(*appearance));
        if (!appearance) return;
        api.g_object_set_data_full(button, button_appearance_key, appearance, free);
        api.g_signal_connect_data(button, "expose-event", (Callback)on_flat_button_expose,
                                  appearance, NULL, 0);
    }
    appearance->font_pixels = font_pixels;
    appearance->bold = bold;
    appearance->foreground = foreground;
    appearance->background = background;
    appearance->border_width = border_width;
    appearance->border_edges = UI_BORDER_ALL;
}

static void set_button_frame_insets(Widget *button, int left, int top, int right, int bottom)
{
    ButtonAppearance *appearance = api.g_object_get_data(button, button_appearance_key);
    if (!appearance) return;
    appearance->left = left;
    appearance->top = top;
    appearance->right = right;
    appearance->bottom = bottom;
}

static void set_button_border_edges(Widget *button, unsigned edges)
{
    ButtonAppearance *appearance = api.g_object_get_data(button, button_appearance_key);
    if (appearance) appearance->border_edges = edges;
}

static void set_styled_button_text(Widget *button, const char *text)
{
    api.gtk_button_set_label(button, text);
    ButtonAppearance *appearance = api.g_object_get_data(button, button_appearance_key);
    if (appearance)
        style_label(api.gtk_bin_get_child(button), appearance->font_pixels,
                    appearance->bold, appearance->foreground);
    api.gtk_widget_queue_draw(button);
}

static Widget *ui_line(unsigned gray)
{
    Widget *line = api.gtk_event_box_new();
    if (line) {
        api.gtk_event_box_set_visible_window(line, 1);
        style_surface(line, gray);
    }
    return line;
}

static bool has_property(Object *object, const char *property)
{
    return object && api.g_object_class_find_property(
        ((const TypeInstance *)object)->g_class, property);
}

static void set_flag(Object *object, const char *property, Bool value)
{
    if (has_property(object, property))
        api.g_object_set(object, property, value, NULL);
}

static bool configure_session(Object *session)
{
    if (!has_property(session, "ssl-strict")) {
        fprintf(stderr, "weread-host: strict TLS verification is unavailable\n");
        return false;
    }

    if (has_property(session, "ssl-use-system-ca-file")) {
        set_flag(session, "ssl-use-system-ca-file", 1);
        Bool system_ca = 0;
        api.g_object_get(session, "ssl-use-system-ca-file", &system_ca, NULL);
        if (!system_ca) return false;
    } else if (has_property(session, "ssl-ca-file")) {
        const char *const candidates[] = {
            "/etc/ssl/certs/ca-certificates.crt",
            "/etc/ssl/certs/ca-bundle.crt",
            "/etc/ssl/cert.pem",
            "/usr/share/curl/curl-ca-bundle.crt",
            "/etc/pki/tls/certs/ca-bundle.crt"
        };
        char *current_ca = NULL;
        api.g_object_get(session, "ssl-ca-file", &current_ca, NULL);
        bool has_ca = current_ca && access(current_ca, R_OK) == 0;
        for (size_t i = 0; !has_ca && i < sizeof(candidates) / sizeof(candidates[0]); ++i) {
            if (access(candidates[i], R_OK) == 0) {
                api.g_object_set(session, "ssl-ca-file", candidates[i], NULL);
                has_ca = true;
            }
        }
        api.g_free(current_ca);
        if (!has_ca) {
            fprintf(stderr, "weread-host: system TLS trust store unavailable\n");
            return false;
        }
    }
    set_flag(session, "allow-tls-fallback", 0);
    api.g_object_set(session, "ssl-strict", 1, NULL);
    Bool strict = 0;
    api.g_object_get(session, "ssl-strict", &strict, NULL);
    return strict != 0;
}

static void configure_view(Widget *view)
{
    Object *settings = api.webkit_web_view_get_settings(view);
    set_flag(settings, "enable-plugins", 0);
    set_flag(settings, "enable-java-applet", 0);
    set_flag(settings, "enable-developer-extras", 0);
    set_flag(settings, "enable-file-access-from-file-uris", 0);
    set_flag(settings, "enable-universal-access-from-file-uris", 0);
    set_flag(settings, "javascript-can-open-windows-automatically", 0);
    set_flag(settings, "enable-default-context-menu", 0);
    set_flag(settings, "enable-private-browsing", 0);
    /* Kindle Voyage's browser/config.xml on stock 5.13.6. */
    if (has_property(settings, "user-agent")) {
        static const char user_agent[] =
            "Mozilla/5.0 (X11; U; Linux armv7l like Android; en-us) "
            "AppleWebKit/531.2+ (KHTML, like Gecko) Version/5.0 Safari/533.2+ Kindle/3.0+";
        api.g_object_set(settings, "user-agent", user_agent, NULL);
    }
}

/* Lab126's published libsoup SSL integration adds a required revocation
 * callback to its normal certificate validation. Use that platform's own
 * Certman library and system database. Generic WebKitGTK/libsoup builds do
 * not have this extension and keep their ordinary system trust validation. */
typedef Bool (*RevocationHandler)(void *, int, void *, int, Bool);
static struct {
    void (*add_handler)(Object *, RevocationHandler);
    void *(*lipc_open)(void);
    void (*lipc_close)(void *);
    int (*init)(void *, const char *);
    int (*check)(void *, int, void *, int, Bool);
    void (*deinit)(void);
    int (*sqlite_open)(const char *, void **, int, const char *);
    int (*sqlite_prepare)(void *, const char *, int, void **, const char **);
    int (*sqlite_step)(void *);
    const unsigned char *(*sqlite_column_text)(void *, int);
    int (*sqlite_finalize)(void *);
    int (*sqlite_close)(void *);
    void *lipc;
    bool initialized;
} stock_revocation;
static pthread_mutex_t revocation_lock = PTHREAD_MUTEX_INITIALIZER;

static const char stock_revocation_path[] = "/var/local/certman/revoked.db";

enum {
    SQLITE_OK = 0,
    SQLITE_OPEN_READONLY = 1,
    SQLITE_ROW = 100,
    SQLITE_DONE = 101
};

static bool stock_revocation_database_available(const char *path)
{
    static const char signature[] = "SQLite format 3";
    int fd = open(path, O_RDONLY | O_NONBLOCK);
    if (fd < 0) return false;
    struct stat info;
    char header[sizeof(signature)];
    bool ok = fstat(fd, &info) == 0 && S_ISREG(info.st_mode) &&
              read(fd, header, sizeof(header)) == (ssize_t)sizeof(header) &&
              !memcmp(header, signature, sizeof(header));
    close(fd);
    return ok;
}

static bool load_sqlite_api(void *library)
{
    stock_revocation.sqlite_open = (__typeof__(stock_revocation.sqlite_open))
        dlsym(library, "sqlite3_open_v2");
    stock_revocation.sqlite_prepare = (__typeof__(stock_revocation.sqlite_prepare))
        dlsym(library, "sqlite3_prepare_v2");
    stock_revocation.sqlite_step = (__typeof__(stock_revocation.sqlite_step))
        dlsym(library, "sqlite3_step");
    stock_revocation.sqlite_column_text = (__typeof__(stock_revocation.sqlite_column_text))
        dlsym(library, "sqlite3_column_text");
    stock_revocation.sqlite_finalize = (__typeof__(stock_revocation.sqlite_finalize))
        dlsym(library, "sqlite3_finalize");
    stock_revocation.sqlite_close = (__typeof__(stock_revocation.sqlite_close))
        dlsym(library, "sqlite3_close");
    return stock_revocation.sqlite_open && stock_revocation.sqlite_prepare &&
           stock_revocation.sqlite_step && stock_revocation.sqlite_column_text &&
           stock_revocation.sqlite_finalize && stock_revocation.sqlite_close;
}

/* Certman can report "not revoked" even when its database is corrupt.
 * Verify the real, existing stock database once before CertmanInit, using
 * SQLite's read-only API and the same schema the stock validator queries. */
static bool validate_revocation_database(const char *path)
{
    if (!stock_revocation_database_available(path)) return false;
    void *db = NULL;
    int result = stock_revocation.sqlite_open(path, &db, SQLITE_OPEN_READONLY, NULL);
    if (result != SQLITE_OK) {
        if (db) stock_revocation.sqlite_close(db);
        return false;
    }
    void *statement = NULL;
    bool valid = stock_revocation.sqlite_prepare(db, "PRAGMA quick_check", -1,
                                                   &statement, NULL) == SQLITE_OK &&
                 stock_revocation.sqlite_step(statement) == SQLITE_ROW;
    if (valid) {
        const unsigned char *text = stock_revocation.sqlite_column_text(statement, 0);
        valid = text && !strcmp((const char *)text, "ok") &&
                stock_revocation.sqlite_step(statement) == SQLITE_DONE;
    }
    if (statement) stock_revocation.sqlite_finalize(statement);
    const char *const queries[] = {
        "SELECT id, standAlone, issuerId FROM invalid_issuer LIMIT 1",
        "SELECT id, certId FROM invalid_cert LIMIT 1"
    };
    for (size_t i = 0; valid && i < sizeof(queries) / sizeof(queries[0]); ++i) {
        statement = NULL;
        valid = stock_revocation.sqlite_prepare(db, queries[i], -1, &statement, NULL) == SQLITE_OK &&
                stock_revocation.sqlite_step(statement) == SQLITE_ROW;
        if (statement) stock_revocation.sqlite_finalize(statement);
    }
    if (stock_revocation.sqlite_close(db) != SQLITE_OK) valid = false;
    return valid;
}

static bool load_stock_revocation_support(void)
{
    stock_revocation.add_handler = (__typeof__(stock_revocation.add_handler))
        dlsym(RTLD_DEFAULT, "soup_session_add_certificate_handler");
    if (!stock_revocation.add_handler) return true;
    void *lipc = dlopen("liblipc.so.1", RTLD_NOW | RTLD_GLOBAL);
    void *certman = dlopen("libcertman.so.1", RTLD_NOW | RTLD_GLOBAL);
    void *sqlite = dlopen("libsqlite3.so.0", RTLD_NOW | RTLD_GLOBAL);
    if (!lipc || !certman || !sqlite || !load_sqlite_api(sqlite)) return false;
    stock_revocation.lipc_open = (__typeof__(stock_revocation.lipc_open))
        dlsym(lipc, "LipcOpenNoName");
    stock_revocation.lipc_close = (__typeof__(stock_revocation.lipc_close))
        dlsym(lipc, "LipcClose");
    stock_revocation.init = (__typeof__(stock_revocation.init)) dlsym(certman, "CertmanInit");
    stock_revocation.check = (__typeof__(stock_revocation.check))
        dlsym(certman, "CertmanCheckCertValidity");
    stock_revocation.deinit = (__typeof__(stock_revocation.deinit))
        dlsym(certman, "CertmanDeinit");
    return stock_revocation.lipc_open && stock_revocation.lipc_close &&
           stock_revocation.init && stock_revocation.check && stock_revocation.deinit &&
           stock_revocation_database_available(stock_revocation_path);
}

static Bool stock_certificate_revoked(void *issuer, int issuer_size, void *certificate,
                                       int certificate_size, Bool is_server)
{
    if (!issuer || issuer_size <= 0 || !certificate || certificate_size <= 0)
        return 1;
    pthread_mutex_lock(&revocation_lock);
    /* Stock Certman returns 0 for a valid cached certificate, 1 for a
     * certificate not revoked by the database, 2 for revoked, and 3 for
     * errors. A callback TRUE means the connection must be rejected. */
    bool reject = true;
    if (stock_revocation.initialized) {
        int status = stock_revocation.check(issuer, issuer_size, certificate,
                                             certificate_size, is_server);
        reject = status != 0 && status != 1;
    }
    pthread_mutex_unlock(&revocation_lock);
    return reject;
}

static void cleanup_stock_revocation(void)
{
    pthread_mutex_lock(&revocation_lock);
    if (stock_revocation.initialized) {
        stock_revocation.initialized = false;
        stock_revocation.deinit();
    }
    if (stock_revocation.lipc) {
        stock_revocation.lipc_close(stock_revocation.lipc);
        stock_revocation.lipc = NULL;
    }
    pthread_mutex_unlock(&revocation_lock);
}

static char *private_revocation_cache(const char *cookie_file)
{
    const char *separator = strrchr(cookie_file, '/');
    const char suffix[] = "/certman";
    if (!separator || separator == cookie_file) return NULL;
    size_t parent_length = (size_t)(separator - cookie_file);
    char *path = malloc(parent_length + sizeof(suffix));
    if (!path) return NULL;
    memcpy(path, cookie_file, parent_length);
    memcpy(path + parent_length, suffix, sizeof(suffix));
    if (mkdir(path, 0700) != 0 && errno != EEXIST) {
        free(path);
        return NULL;
    }
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_DIRECTORY);
    struct stat info;
    bool ok = fd >= 0 && fstat(fd, &info) == 0 && S_ISDIR(info.st_mode) &&
              info.st_uid == geteuid() && fchmod(fd, 0700) == 0;
    if (fd >= 0) close(fd);
    if (!ok) {
        free(path);
        return NULL;
    }
    return path;
}

static bool start_stock_revocation(Object *session, const char *cookie_file)
{
    if (!stock_revocation.add_handler) return true;
    if (!validate_revocation_database(stock_revocation_path)) return false;
    char *cache = private_revocation_cache(cookie_file);
    if (!cache) return false;
    stock_revocation.lipc = stock_revocation.lipc_open();
    bool initialized = stock_revocation.lipc &&
                       stock_revocation.init(stock_revocation.lipc, cache) != 0;
    free(cache);
    if (!initialized) {
        cleanup_stock_revocation();
        return false;
    }
    stock_revocation.initialized = true;
    if (atexit(cleanup_stock_revocation) != 0) {
        cleanup_stock_revocation();
        return false;
    }
    stock_revocation.add_handler(session, stock_certificate_revoked);
    return true;
}

static bool secure_cookie_file(const char *path)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_NOFOLLOW | O_NONBLOCK, 0600);
    if (fd < 0) return false;
    struct stat info;
    bool ok = fstat(fd, &info) == 0 && S_ISREG(info.st_mode) &&
              info.st_uid == geteuid() && info.st_nlink == 1 &&
              fchmod(fd, 0600) == 0;
    close(fd);
    return ok;
}

static bool install_cookie_jar(Object *session, const char *path)
{
    if (!secure_cookie_file(path)) {
        fprintf(stderr, "weread-host: cannot open private cookie file\n");
        return false;
    }
    Object *jar = api.soup_cookie_jar_text_new(path, 0);
    if (!jar) return false;
    Type jar_type = api.soup_cookie_jar_get_type();
    api.soup_session_remove_feature_by_type(session, jar_type);
    api.soup_session_add_feature(session, jar);
    bool installed = api.soup_session_get_feature(session, jar_type) == jar;
    api.g_object_unref(jar);
    return installed;
}

static bool is_https(const char *uri)
{
    static const char scheme[] = "https://";
    if (!uri || strncasecmp(uri, scheme, sizeof(scheme) - 1) != 0)
        return false;
    const char *authority = uri + sizeof(scheme) - 1;
    size_t authority_length = strcspn(authority, "/?#");
    if (!authority_length) return false;
    for (const unsigned char *p = (const unsigned char *)uri; *p; ++p)
        if (*p <= 0x20 || *p == 0x7f || *p == '\\') return false;
    return true;
}

/* An explicit port 443 is the same HTTPS origin. User-info and alternative
 * host spellings deliberately do not qualify for reader-script injection. */
static bool matches_authority(const char *authority, size_t length, const char *host)
{
    size_t expected = strlen(host);
    if (strncasecmp(authority, host, expected) != 0) return false;
    return length == expected ||
           (length == expected + 4 && !memcmp(authority + expected, ":443", 4));
}

static bool is_official_origin(const char *uri)
{
    if (!is_https(uri)) return false;
    const char *authority = uri + sizeof("https://") - 1;
    size_t length = strcspn(authority, "/?#");
    return matches_authority(authority, length, INK_HOST) ||
           matches_authority(authority, length, READER_HOST);
}

static bool is_safe_subresource(const char *uri)
{
    return is_https(uri) ||
           (uri && (!strcasecmp(uri, "about:blank") ||
                    !strncasecmp(uri, "data:", 5) ||
                    !strncasecmp(uri, "blob:", 5)));
}

typedef struct {
    bool held;
    bool owned;
    bool released;
    uint32_t release_time;
} KeyState;

/* X11 autorepeat may synthesize release/press with the same timestamp. */
static bool key_press(KeyState *key, uint32_t time)
{
    bool repeat = key->held || (key->released && key->release_time == time);
    key->held = true;
    key->released = false;
    return !repeat;
}

static void key_release(KeyState *key, uint32_t time)
{
    key->held = false;
    key->released = true;
    key->release_time = time;
}

typedef enum {
    INPUT_GATE_UNREPORTED,
    INPUT_GATE_UNFOCUSED,
    INPUT_GATE_MENU,
    INPUT_GATE_AWAKE_UNCONFIRMED,
    INPUT_GATE_PREFERENCE_DISABLED,
    INPUT_GATE_DOCUMENT_UNVERIFIED,
    INPUT_GATE_CONTROLS_UNRECOGNIZED,
    INPUT_GATE_CONTROLS_UNAVAILABLE,
    INPUT_GATE_READY
} InputGate;

typedef enum {
    PAGEPRESS_PREFERENCE_UNKNOWN,
    PAGEPRESS_PREFERENCE_ENABLED,
    PAGEPRESS_PREFERENCE_DISABLED
} PagePressPreference;

typedef enum {
    RUN_MODE_UNSPECIFIED,
    RUN_MODE_NORMAL,
    RUN_MODE_NO_FRAMEWORK
} RunMode;

typedef struct {
    const char *app_dir;
    const char *cookie_file;
    const char *ready_file;
    const char *awake_file;
    const char *preference_file;
    const char *quick_settings_helper;
    RunMode mode;
    bool mapped_input;
    bool probe;
} Options;

typedef struct {
    int columns, status_height, row_height, main_height;
    int footer_y, footer_height, total_height;
    int exit_frame_width, exit_frame_height;
    Allocation close, actions[4], refresh, exit, battery, battery_icon;
} MenuGeometry;

typedef struct {
    Options options;
    Widget *window;
    Widget *view;
    Widget *content_box;
    Widget *layout;
    Widget *error_panel;
    Widget *error_retry;
    Widget *error_compat;
    Widget *error_exit;
    Widget *error_body_alignment;
    Widget *error_footer_alignment;
    Widget *error_top_space;
    Widget *error_title;
    Widget *error_rule;
    Widget *error_info;
    Widget *error_note;
    Widget *error_note_line;
    Widget *error_note_gap;
    Widget *error_title_gap;
    Widget *error_info_gap;
    Widget *error_note_top_gap;
    Widget *error_note_bottom_gap;
    Widget *error_buttons_gap;
    Widget *error_bottom_space;
    int error_width;
    int error_height;
    Widget *menu;
    Widget *menu_body;
    Widget *menu_lines[6];
    Widget *menu_refresh;
    Widget *battery_label;
    Widget *battery_icon;
    int battery_percent;
    Widget *brightness_panel;
    Widget *menu_brightness;
    Widget *brightness_back;
    Widget *brightness_minus;
    Widget *brightness_plus;
    Widget *brightness_exit;
    Widget *brightness_label;
    Widget *brightness_track;
    Widget *brightness_layout;
    Widget *brightness_title;
    Widget *brightness_status;
    Widget *brightness_header_rule;
    Widget *brightness_footer_rule;
    Widget *brightness_bottom_rule;
    Widget *menu_handle;
    Widget *handle_box;
    Widget *hotspot;
    Widget *menu_close;
    Widget *menu_exit;
    Widget *reader_area;
    Widget *actions[3];
    FsrInput *fsr;
    FrontlightAsync *frontlight;
    pid_t quick_settings_pid;
    int64_t quick_settings_deadline;
    bool quick_settings_cancelled;
    char *adapter_source;
    char *diagnostics_marker;
    char *diagnostics_log;
    char *preference_request;
    char *refresh_retry_uri;
    bool resources_configured;
    ResourceDiagnostics resources;
    bool loaded;
    bool load_failed;
    bool request_started;
    bool committed;
    bool adapter_injected;
    bool error_visible;
    bool compat_requested;
    int64_t load_deadline;
    bool menu_open;
    bool brightness_open;
    bool brightness_known;
    bool brightness_dragging;
    bool brightness_pending;
    bool brightness_failed;
    int brightness_level;
    int brightness_target;
    int brightness_preview;
    int brightness_display;
    int brightness_requested_level;
    unsigned int brightness_token;
    unsigned int brightness_latest_token;
    int brightness_request_kind;
    int brightness_request_direction;
    bool original_layout;
    bool hotspot_wanted;
    bool hotspot_visible;
    bool handle_visible;
    bool touch_down;
    bool touch_forwarded;
    bool touch_dragged;
    bool touch_passthrough;
    bool touch_cancelled;
    double touch_x, touch_y;
    uint32_t touch_time;
    unsigned int touch_button;
    unsigned int document_epoch;
    unsigned int touch_epoch;
    UInt hold_timer;
    Event *touch_press;
    int viewport_width, viewport_height;
    MenuGeometry menu_geometry;
    bool focused;
    bool reader_status_known;
    bool reader_turn_ready;
    bool adapter_status_known;
    unsigned int adapter_status_code;
    InputGate input_gate;
    bool whisper_touch_enabled;
    bool preference_reported;
    PagePressPreference preference;
    bool ready;
    bool running;
    bool failed;
    KeyState keys[2];
} App;

static volatile sig_atomic_t quit_requested;
static volatile sig_atomic_t focus_requested;
static volatile sig_atomic_t power_changed;

static void on_signal(int number)
{
    if (number == SIGUSR1) focus_requested = 1;
    else if (number == SIGUSR2) power_changed = 1;
    else quit_requested = 1;
}

static bool main_frame(App *app, void *frame)
{
    return frame == api.webkit_web_view_get_main_frame(app->view);
}

static bool official_document(App *app)
{
    return app->loaded &&
           is_official_origin(api.webkit_web_view_get_uri(app->view)) &&
           is_official_origin(api.webkit_web_frame_get_uri(
               api.webkit_web_view_get_main_frame(app->view)));
}

/* The native refresh action uses the actual first-party page, independently
 * of document readiness and the reader adapter. During an initial provisional
 * load, WebKit may expose the target URI before the main frame has one. */
static const char *refresh_target(App *app, bool *reload)
{
    if (!app->request_started || app->error_visible) return NULL;
    const char *uri = api.webkit_web_view_get_uri(app->view);
    const char *frame_uri = api.webkit_web_frame_get_uri(
        api.webkit_web_view_get_main_frame(app->view));
    if (!is_official_origin(uri)) return NULL;
    *reload = is_official_origin(frame_uri);
    if (*reload || (!app->committed && !app->loaded &&
        (!frame_uri || !*frame_uri || !strcasecmp(frame_uri, "about:blank"))))
        return uri;
    return NULL;
}

static void set_refresh_action(App *app)
{
    if (!app->menu_refresh) return;
    bool reload;
    api.gtk_widget_set_sensitive(app->menu_refresh, refresh_target(app, &reload) != NULL);
}

#define OFFICIAL_JS_GUARD \
    "var h=location.hostname.toLowerCase();if(location.protocol!=='https:'||" \
    "(h!=='" INK_HOST "'&&h!=='" READER_HOST "')||(location.port&&location.port!=='443'))return;"

static const char *const action_scripts[] = {
    "(function(){" OFFICIAL_JS_GUARD "var a=window.__wereadVoyageReader;return !!(a&&a.bookshelf());})();",
    "(function(){" OFFICIAL_JS_GUARD "var a=window.__wereadVoyageReader;return !!(a&&a.contents());})();",
    NULL, /* The user may explicitly hide or restore the current official toolbar. */
    "(function(){" OFFICIAL_JS_GUARD "var a=window.__wereadVoyageReader;"
    "return !!(a&&a.isReading()&&!a.hasOverlay()&&a.turnPage('previous'));})();",
    "(function(){" OFFICIAL_JS_GUARD "var a=window.__wereadVoyageReader;"
    "return !!(a&&a.isReading()&&!a.hasOverlay()&&a.turnPage('next'));})();"
};

/* The optional diagnostics use fixed local event labels and timestamps only. */
static bool diagnostics_enabled(App *app)
{
    return app->diagnostics_marker && app->diagnostics_log &&
           access(app->diagnostics_marker, F_OK) == 0;
}

static void log_event(App *app, const char *label)
{
    if (!diagnostics_enabled(app)) return;
    int fd = open(app->diagnostics_log,
                  O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW | O_NONBLOCK, 0600);
    if (fd < 0) return;
    struct stat info;
    if (fstat(fd, &info) == 0 && S_ISREG(info.st_mode) && info.st_nlink == 1) {
        char timestamp[32];
        char line[256];
        time_t now = time(NULL);
        struct tm local;
        if (localtime_r(&now, &local) &&
            strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", &local)) {
            int length = snprintf(line, sizeof(line), "%s gtk %s\n", timestamp, label);
            if (length > 0 && (size_t)length < sizeof(line))
                (void)write(fd, line, (size_t)length);
        }
    }
    close(fd);
}

/* The stock WebKit 1.x build does not require a per-resource error signal.
 * Optional SoupSession completion diagnostics supply network status classes
 * without retaining request details. No callback is installed by default. */
static pthread_mutex_t resource_diagnostics_lock = PTHREAD_MUTEX_INITIALIZER;

static void flush_resource_diagnostics(App *app, bool force)
{
    if (!app->resources_configured) return;
    char label[192];
    bool report = false;
    int64_t now = api.g_get_monotonic_time();
    pthread_mutex_lock(&resource_diagnostics_lock);
    if (app->resources.enabled && (force || now >= app->resources.report_after)) {
        if (diagnostics_enabled(app))
            report = resource_diagnostics_summary(&app->resources, now, force,
                                                   label, sizeof(label));
        else
            resource_diagnostics_begin(&app->resources, false, now);
    }
    pthread_mutex_unlock(&resource_diagnostics_lock);
    if (report) log_event(app, label);
}

static void begin_resource_cycle(App *app)
{
    if (!app->resources_configured) return;
    flush_resource_diagnostics(app, true);
    pthread_mutex_lock(&resource_diagnostics_lock);
    resource_diagnostics_begin(&app->resources, diagnostics_enabled(app),
                                api.g_get_monotonic_time());
    pthread_mutex_unlock(&resource_diagnostics_lock);
}

static void count_blocked_resource(App *app, const char *uri, bool redirect)
{
    if (!app->resources_configured) return;
    pthread_mutex_lock(&resource_diagnostics_lock);
    resource_diagnostics_block(&app->resources, uri, redirect);
    pthread_mutex_unlock(&resource_diagnostics_lock);
}

static void on_soup_unqueued(Object *session, Object *message, void *data)
{
    (void)session;
    App *app = data;
    pthread_mutex_lock(&resource_diagnostics_lock);
    if (app->resources.enabled && has_property(message, "status-code")) {
        UInt status = 0;
        api.g_object_get(message, "status-code", &status, NULL);
        resource_diagnostics_status(&app->resources, status);
    }
    pthread_mutex_unlock(&resource_diagnostics_lock);
}

static void configure_resource_diagnostics(App *app, Object *session)
{
    app->resources_configured = diagnostics_enabled(app);
    if (!app->resources_configured) return;
    Type (*session_type)(void) = dlsym(RTLD_DEFAULT, "soup_session_get_type");
    bool network = session_type && api.g_signal_lookup("request-unqueued", session_type()) &&
        api.g_signal_connect_data(session, "request-unqueued", (Callback)on_soup_unqueued,
                                  app, NULL, 0) != 0;
    log_event(app, network ? "resources monitor=network-and-policy" :
                             "resources monitor=policy-only");
}

static void stop_resource_diagnostics(App *app)
{
    if (!app->resources_configured) return;
    flush_resource_diagnostics(app, true);
    pthread_mutex_lock(&resource_diagnostics_lock);
    resource_diagnostics_begin(&app->resources, false, 0);
    pthread_mutex_unlock(&resource_diagnostics_lock);
}

/* The stock Voyage window manager reads these title properties and
 * forwards PagePress as X11 PageUp/PageDown. Change only on eligibility
 * transitions, leaving the native user preference and ASR mode to stock. */
static void set_whisper_touch(App *app, bool enabled)
{
    if (app->whisper_touch_enabled == enabled) return;
    app->whisper_touch_enabled = enabled;
    api.gtk_window_set_title(app->window, enabled ? APP_TITLE_WT_ON : APP_TITLE_WT_OFF);
    log_event(app, enabled ? "input wm-whisper-touch=enabled" :
                            "input wm-whisper-touch=disabled");
}

static void on_fsr_log(void *data, const char *message)
{
    log_event(data, message);
}

static void log_direction(App *app, int direction, const char *source)
{
    if (!app->diagnostics_marker) return;
    char label[64];
    snprintf(label, sizeof(label), "input %s direction=%s", source,
             direction < 0 ? "previous" : "next");
    log_event(app, label);
}

/* Poll only local UI state using fixed code. It cannot invoke anything native.
 * A positive result is used exclusively to enable the user-configured PagePress
 * adapter while the native window is still focused and the menu is closed. */
static void *evaluate_main_value(App *app, const char *script, void **context)
{
    *context = api.webkit_web_frame_get_global_context(
        api.webkit_web_view_get_main_frame(app->view));
    if (!*context) return NULL;
    void *source = api.JSStringCreateWithUTF8CString(script);
    if (!source) return NULL;
    void *exception = NULL;
    void *value = api.JSEvaluateScript(*context, source, NULL, NULL, 1, &exception);
    api.JSStringRelease(source);
    return exception ? NULL : value;
}

static bool evaluate_main_boolean(App *app, const char *script)
{
    void *context;
    void *value = evaluate_main_value(app, script, &context);
    return value && api.JSValueIsBoolean(context, value) &&
           api.JSValueToBoolean(context, value);
}

static bool evaluate_boolean(App *app, const char *script)
{
    return official_document(app) && evaluate_main_boolean(app, script);
}

static void update_native_entry(App *app);

static void sync_toolbar_action(App *app)
{
    static const char hidden_script[] =
        "(function(){" OFFICIAL_JS_GUARD "var a=window.__wereadVoyageReader;"
        "return !!(a&&!a.isOriginalLayout());})();";
    app->original_layout = !evaluate_boolean(app, hidden_script);
    if (app->actions[2]) {
        const char *label = app->original_layout ? "隐藏底栏" : "恢复底栏";
        if (app->menu_body) set_styled_button_text(app->actions[2], label);
        else api.gtk_button_set_label(app->actions[2], label);
    }
}

static bool perform_action(App *app, unsigned int action)
{
    static const char *const names[] = {"bookshelf", "contents", "toolbar", "previous", "next"};
    const char *name = names[action];
    const char *script = action_scripts[action];
    if (action == 2 && official_document(app)) {
        /* Honor the label the user saw when this menu was opened. A page
         * transition may already have restored the site's controls. */
        name = app->original_layout ? "hide-toolbar" : "restore-toolbar";
        script = app->original_layout ?
            "(function(){" OFFICIAL_JS_GUARD "var a=window.__wereadVoyageReader;"
            "return !!(a&&a.hideToolbar());})();" :
            "(function(){" OFFICIAL_JS_GUARD "var a=window.__wereadVoyageReader;"
            "return !!(a&&a.restoreOriginalLayout());})();";
    }
    bool succeeded = script && evaluate_boolean(app, script);
    if (action == 2) {
        sync_toolbar_action(app);
        log_event(app, app->original_layout ? "layout preference=original" :
                                             "layout preference=visual-hidden");
        update_native_entry(app);
    }
    char label[64];
    snprintf(label, sizeof(label), "action %s result=%s", name,
             succeeded ? "accepted" : "unavailable");
    log_event(app, label);
    return succeeded;
}

static bool reader_can_turn(App *app)
{
    static const char script[] =
        "(function(){" OFFICIAL_JS_GUARD
        "var a=window.__wereadVoyageReader;if(!a)return false;"
        "var s=a.refresh();return !!(s.recognized&&s.canPageTurn&&!a.hasOverlay()&&"
        "!document.hidden&&!document.webkitHidden);})();";
    return evaluate_boolean(app, script);
}

/* Encode only allowlisted reason/recognition values and bounded counts.
 * With diagnostics enabled the same refresh also reports turn readiness,
 * so the device does not need another periodic DOM scan. */
static bool decode_reader_status(App *app, double number, bool *turn_ready)
{
    static const char *const reasons[] = {
        "unavailable", "unrecognized-toolbar", "toolbar-shown", "controls-incomplete",
        "toolbar-folded", "layout-unconfirmed", "page-interaction", "adapter-unavailable"
    };
    static const char *const methods[] = {"none", "semantic", "geometry"};
    if (!(number >= 0 && number <= 172799)) return false;
    unsigned int encoded = (unsigned int)number;
    if (number != (double)encoded) return false;
    bool ready = encoded >= 100000;
    unsigned int code = encoded % 100000;
    unsigned int reason = code / 10000;
    unsigned int method = (code / 1000) % 10;
    unsigned int matched = (code / 100) % 10;
    unsigned int groups = code % 100;
    if (reason >= sizeof(reasons) / sizeof(reasons[0]) ||
        method >= sizeof(methods) / sizeof(methods[0]) || matched > 7) return false;
    *turn_ready = ready;
    if (!app->adapter_status_known || app->adapter_status_code != code) {
        app->adapter_status_known = true;
        app->adapter_status_code = code;
        char label[100];
        snprintf(label, sizeof(label), "reader discovery reason=%s method=%s matched=%u groups=%u",
                 reasons[reason], methods[method], matched, groups);
        log_event(app, label);
    }
    return true;
}

static bool poll_reader_ready(App *app)
{
    static const char diagnostic_script[] =
        "(function(){" OFFICIAL_JS_GUARD
        "var a=window.__wereadVoyageReader;if(!a)return 0;var s=a.refresh();"
        "var reasons=['','unrecognized-toolbar','toolbar-shown','controls-incomplete',"
        "'toolbar-folded','layout-unconfirmed','page-interaction','adapter-unavailable'];"
        "var reason=0;for(var i=1;i<reasons.length;i++)if(s.reason===reasons[i])reason=i;"
        "var method=s.recognition==='semantic'?1:(s.recognition==='geometry'?2:0);"
        "var matched=typeof s.matchedControls==='number'?s.matchedControls:0;"
        "var groups=typeof s.candidateGroups==='number'?s.candidateGroups:0;"
        "if(matched<0||matched>7||matched%1!==0||groups<0||groups>99||groups%1!==0)return -1;"
        "var ready=s.recognized&&s.canPageTurn&&!a.hasOverlay()&&!document.hidden&&!document.webkitHidden;"
        "return (ready?100000:0)+reason*10000+method*1000+matched*100+groups;})();";
    if (diagnostics_enabled(app) && official_document(app) &&
        api.JSValueIsNumber && api.JSValueToNumber) {
        void *context, *exception = NULL;
        void *value = evaluate_main_value(app, diagnostic_script, &context);
        if (value && api.JSValueIsNumber(context, value)) {
            double number = api.JSValueToNumber(context, value, &exception);
            bool ready;
            if (!exception && decode_reader_status(app, number, &ready)) return ready;
        }
    } else {
        app->adapter_status_known = false;
    }
    return reader_can_turn(app);
}

static bool awake_for_mapping(App *app)
{
    return app->options.awake_file && access(app->options.awake_file, F_OK) == 0;
}

static PagePressPreference read_pagepress_preference(App *app)
{
    if (!app->options.preference_file ||
        (app->preference_request && access(app->preference_request, F_OK) == 0))
        return PAGEPRESS_PREFERENCE_UNKNOWN;
    int fd = open(app->options.preference_file, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return PAGEPRESS_PREFERENCE_UNKNOWN;
    char value[16];
    ssize_t length = read(fd, value, sizeof(value) - 1);
    close(fd);
    if (length <= 0 || length >= (ssize_t)sizeof(value) - 1)
        return PAGEPRESS_PREFERENCE_UNKNOWN;
    if (value[length - 1] == '\n') --length;
    if (length == 7 && !memcmp(value, "enabled", 7)) return PAGEPRESS_PREFERENCE_ENABLED;
    if (length == 8 && !memcmp(value, "disabled", 8)) return PAGEPRESS_PREFERENCE_DISABLED;
    return PAGEPRESS_PREFERENCE_UNKNOWN;
}

static void report_preference(App *app, PagePressPreference preference)
{
    static const char *const names[] = {"unknown", "enabled", "disabled"};
    if (app->preference_reported && app->preference == preference) return;
    app->preference_reported = true;
    app->preference = preference;
    char label[64];
    snprintf(label, sizeof(label), "input preference=%s", names[preference]);
    log_event(app, label);
}

static void refresh_preference_after_focus(App *app, bool request)
{
    if (!app->options.preference_file) return;
    unlink(app->options.preference_file);
    if (app->preference_request) {
        if (request) {
            int fd = open(app->preference_request,
                          O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
            if (fd >= 0) close(fd);
        } else {
            unlink(app->preference_request);
        }
    }
    report_preference(app, PAGEPRESS_PREFERENCE_UNKNOWN);
}

static InputGate mapping_gate(App *app, bool awake, bool turn_ready,
                              PagePressPreference preference)
{
    static const char recognized_script[] =
        "(function(){" OFFICIAL_JS_GUARD
        "var a=window.__wereadVoyageReader;return !!(a&&a.isReading());})();";
    if (!app->focused) return INPUT_GATE_UNFOCUSED;
    if (app->menu_open) return INPUT_GATE_MENU;
    if (!awake) return INPUT_GATE_AWAKE_UNCONFIRMED;
    if (preference == PAGEPRESS_PREFERENCE_DISABLED) return INPUT_GATE_PREFERENCE_DISABLED;
    if (!official_document(app)) return INPUT_GATE_DOCUMENT_UNVERIFIED;
    if (turn_ready) return INPUT_GATE_READY;
    return evaluate_boolean(app, recognized_script) ?
        INPUT_GATE_CONTROLS_UNAVAILABLE : INPUT_GATE_CONTROLS_UNRECOGNIZED;
}

static void report_input_gate(App *app, InputGate gate)
{
    static const char *const names[] = {
        "", "unfocused", "menu-open", "awake-unconfirmed", "preference-disabled",
        "document-unverified", "controls-unrecognized", "controls-unavailable", "ready"
    };
    if (!app->options.mapped_input || app->input_gate == gate) return;
    app->input_gate = gate;
    char label[64];
    snprintf(label, sizeof(label), "input gate=%s", names[gate]);
    log_event(app, label);
}

static void suspend_fsr(App *app)
{
    if (app->fsr) {
        bool was_active = fsr_input_is_active(app->fsr);
        fsr_input_set_active(app->fsr, 0);
        if (was_active) {
            memset(app->keys, 0, sizeof(app->keys));
            log_event(app, "input evdev-released");
        }
    }
}

static void raise_widget_window(Widget *widget)
{
    void *window = api.gtk_widget_get_window(widget);
    if (window) api.gdk_window_raise(window);
}

static void apply_native_entry(App *app)
{
    bool available = !app->menu_open && !app->error_visible;
    bool hotspot = available && app->hotspot_wanted;
    bool handle = available && !hotspot;
    /* Keep an intercepted gesture on its original input window until release. */
    if (app->touch_down) {
        hotspot = app->hotspot_visible;
        handle = false;
    }
    if (app->hotspot && app->hotspot_visible != hotspot) {
        app->hotspot_visible = hotspot;
        if (hotspot) api.gtk_widget_show(app->hotspot);
        else api.gtk_widget_hide(app->hotspot);
        log_event(app, hotspot ? "hotspot active" : "hotspot inactive");
    }
    if (app->handle_box && app->handle_visible != handle) {
        app->handle_visible = handle;
        if (handle) {
            api.gtk_widget_show_all(app->handle_box);
            raise_widget_window(app->handle_box);
        } else {
            api.gtk_widget_hide(app->handle_box);
        }
    }
}

static bool native_hotspot_eligible(App *app, bool refresh)
{
    static const char reading_script[] =
        "(function(){" OFFICIAL_JS_GUARD
        "var a=window.__wereadVoyageReader;return !!(a&&a.isReading()&&!a.hasOverlay());})();";
    static const char refreshed_script[] =
        "(function(){" OFFICIAL_JS_GUARD
        "var a=window.__wereadVoyageReader;return !!(a&&a.refresh().recognized&&!a.hasOverlay());})();";
    return app->focused && evaluate_boolean(app, refresh ? refreshed_script : reading_script);
}

static void update_native_entry(App *app)
{
    app->hotspot_wanted = native_hotspot_eligible(app, false);
    apply_native_entry(app);
}

static Bool poll_reader(void *data)
{
    App *app = data;
    bool turn_ready = app->focused && !app->menu_open && poll_reader_ready(app);
    if (app->loaded && app->focused && !app->menu_open &&
        (!app->reader_status_known || app->reader_turn_ready != turn_ready)) {
        app->reader_status_known = true;
        app->reader_turn_ready = turn_ready;
        log_event(app, turn_ready ? "reader turn-ready=1" : "reader turn-ready=0");
    }
    bool awake = awake_for_mapping(app);
    PagePressPreference preference = read_pagepress_preference(app);
    report_preference(app, preference);
    bool eligible = turn_ready && awake && preference != PAGEPRESS_PREFERENCE_DISABLED;
    set_whisper_touch(app, eligible);
    if (app->options.mapped_input)
        report_input_gate(app, mapping_gate(app, awake, turn_ready, preference));
    if (app->fsr) {
        bool was_active = fsr_input_is_active(app->fsr);
        bool active = fsr_input_set_active(app->fsr,
            eligible && preference == PAGEPRESS_PREFERENCE_ENABLED);
        if (was_active != active) {
            memset(app->keys, 0, sizeof(app->keys));
            log_event(app, active ? "input evdev-grabbed" : "input evdev-released");
        }
    }
    if (!app->menu_open) update_native_entry(app);
    return 1;
}

static void on_fsr_turn(void *data, int direction)
{
    App *app = data;
    PagePressPreference preference = read_pagepress_preference(app);
    report_preference(app, preference);
    bool awake = awake_for_mapping(app);
    bool turn_ready = app->focused && !app->menu_open && awake && reader_can_turn(app);
    InputGate gate = mapping_gate(app, awake, turn_ready, preference);
    report_input_gate(app, gate);
    if (gate != INPUT_GATE_READY || preference != PAGEPRESS_PREFERENCE_ENABLED) {
        if (gate != INPUT_GATE_READY) set_whisper_touch(app, false);
        suspend_fsr(app);
        return;
    }
    if (direction && fsr_input_is_active(app->fsr)) {
        log_direction(app, direction, "evdev");
        perform_action(app, direction < 0 ? 3U : 4U);
    }
}

static void set_actions(App *app)
{
    static const char *const checks[] = {
        "(function(){" OFFICIAL_JS_GUARD "var a=window.__wereadVoyageReader;"
        "return !!(a&&a.refresh().canBookshelf&&!a.hasOverlay());})();",
        "(function(){" OFFICIAL_JS_GUARD "var a=window.__wereadVoyageReader;"
        "return !!(a&&a.refresh().canContents&&!a.hasOverlay());})();"
    };
    bool available[3];
    for (size_t i = 0; i < sizeof(checks) / sizeof(checks[0]); ++i)
        available[i] = evaluate_boolean(app, checks[i]);
    sync_toolbar_action(app);
    static const char hide_available_script[] =
        "(function(){" OFFICIAL_JS_GUARD "var a=window.__wereadVoyageReader;"
        "return !!(a&&a.refresh().recognized&&!a.hasOverlay());})();";
    available[2] = official_document(app) &&
        (!app->original_layout || evaluate_boolean(app, hide_available_script));
    for (size_t i = 0; i < 3; ++i)
        api.gtk_widget_set_sensitive(app->actions[i], available[i]);
    set_refresh_action(app);
    if (app->menu_open) {
        char label[80];
        snprintf(label, sizeof(label), "menu controls bookshelf=%d contents=%d toolbar=%d",
                 available[0], available[1], available[2]);
        log_event(app, label);
    }
}

/* All controls are child windows of one GtkLayout and one GtkWindow.
 * The WebView always occupies the full allocation; the menu is stacked
 * above it, while the full reader EventBox consumes outside dismissal. */
extern char **environ;

static void poll_quick_settings(App *app)
{
    if (app->quick_settings_pid <= 0) return;
    int status = 0;
    pid_t ended = waitpid(app->quick_settings_pid, &status, WNOHANG);
    if (ended == 0 || (ended < 0 && errno == EINTR)) {
        if (!app->quick_settings_cancelled && app->quick_settings_deadline &&
            api.g_get_monotonic_time() >= app->quick_settings_deadline) {
            kill(-app->quick_settings_pid, SIGKILL);
            app->quick_settings_cancelled = true;
            log_event(app, "brightness native-request=timed-out");
        }
        return;
    }
    if (!app->quick_settings_cancelled) {
        bool accepted = ended == app->quick_settings_pid &&
                        WIFEXITED(status) && WEXITSTATUS(status) == 0;
        log_event(app, accepted ? "brightness native-request=accepted" :
                                  "brightness native-request=unavailable");
    }
    app->quick_settings_pid = 0;
    app->quick_settings_deadline = 0;
    app->quick_settings_cancelled = false;
}

static void cancel_quick_settings(App *app)
{
    poll_quick_settings(app);
    if (app->quick_settings_pid > 0 && !app->quick_settings_cancelled) {
        /* The helper has its own process group, including bounded IPC. */
        kill(-app->quick_settings_pid, SIGKILL);
        app->quick_settings_cancelled = true;
        log_event(app, "brightness native-request=cancelled");
    }
}

static void request_quick_settings(App *app)
{
    if (app->options.mode != RUN_MODE_NORMAL || !app->options.quick_settings_helper)
        return;
    poll_quick_settings(app);
    if (app->quick_settings_pid > 0 || app->viewport_width <= 0 ||
        app->viewport_width > 4096) return;
    char width[16];
    snprintf(width, sizeof(width), "%d", app->viewport_width);
    char *const arguments[] = {
        (char *)"sh", (char *)app->options.quick_settings_helper, width, NULL
    };
    posix_spawnattr_t attributes;
    int prepared = posix_spawnattr_init(&attributes);
    if (prepared != 0) {
        log_event(app, "brightness native-request=unavailable");
        return;
    }
    int result = posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
    if (result == 0) result = posix_spawnattr_setpgroup(&attributes, 0);
    pid_t child = 0;
    if (result == 0)
        result = posix_spawn(&child, "/bin/sh", NULL, &attributes, arguments, environ);
    posix_spawnattr_destroy(&attributes);
    if (result == 0) {
        app->quick_settings_pid = child;
        app->quick_settings_deadline = api.g_get_monotonic_time() + INT64_C(5000000);
        app->quick_settings_cancelled = false;
        log_event(app, "brightness native-request=queued");
    } else {
        log_event(app, "brightness native-request=unavailable");
    }
}

static void reset_brightness(App *app)
{
    if (app->brightness_open) {
        if (app->frontlight) frontlight_async_cancel(app->frontlight);
        cancel_quick_settings(app);
    }
    app->brightness_open = false;
    app->brightness_dragging = false;
    app->brightness_pending = false;
    app->brightness_known = false;
}

static void refresh_battery_badge(App *app)
{
    if (!app->battery_label) return;
    int percent = -1;
    char label[48];
    if (battery_read_percent(&percent) && percent >= 0 && percent <= 100) {
        snprintf(label, sizeof(label), "电量 %d%%", percent);
        char message[48];
        snprintf(message, sizeof(message), "battery percent=%d", percent);
        log_event(app, message);
    } else {
        percent = -1;
        snprintf(label, sizeof(label), "电量 —");
        log_event(app, "battery unavailable");
    }
    app->battery_percent = percent;
    api.gtk_label_set_text(app->battery_label, label);
    if (app->battery_icon) api.gtk_widget_queue_draw(app->battery_icon);
}

static int menu_max(int a, int b)
{
    return a > b ? a : b;
}

static int menu_exit_frame_width(int width, int text_width)
{
    int requested = menu_max(ui_px(width, 280, 48), text_width + 2 * ui_px(width, 32, 8));
    int available = width - ui_px(width, 360, 48) - (width + 2) / 3 - ui_px(width, 40, 8);
    return requested < available ? requested : menu_max(available, 48);
}

static MenuGeometry main_menu_geometry(int width, int height, int columns,
                                       int status_text_height, int action_text_height,
                                       int footer_text_height, int exit_frame_width,
                                       int battery_width, int battery_height)
{
    MenuGeometry geometry = {0};
    int pad = ui_px(width, 16, 8);
    int margin = ui_px(width, 40, 8);
    geometry.columns = columns;
    geometry.status_height = menu_max(ui_px(width, MENU_STATUS_HEIGHT, 48), status_text_height + 2 * pad);
    geometry.row_height = menu_max(ui_px(width, MENU_MAIN_HEIGHT, 48), action_text_height + 2 * pad);
    geometry.main_height = geometry.row_height * (4 / columns);
    int main_end = geometry.status_height + geometry.main_height;
    int gap = menu_max(ui_px(width, 24, 12), height / 5 + ui_px(width, 8, 1) - main_end);
    geometry.footer_y = main_end + gap;
    geometry.exit_frame_width = exit_frame_width;
    geometry.exit_frame_height = menu_max(ui_px(width, 88, 40), footer_text_height + 2 * pad);
    geometry.footer_height = menu_max(ui_px(width, MENU_FOOTER_HEIGHT, 48),
        geometry.exit_frame_height + ui_px(width, 24, 8));
    geometry.total_height = geometry.footer_y + geometry.footer_height + ui_px(width, 4, 2);
    geometry.close = (Allocation){0, 0, ui_px(width, 240, 48), geometry.status_height};
    for (int i = 0; i < 4; ++i) {
        int column = i % columns;
        int left = width * column / columns;
        int right = width * (column + 1) / columns;
        geometry.actions[i] = (Allocation){left, geometry.status_height + i / columns * geometry.row_height,
                                           right - left, geometry.row_height};
    }
    geometry.refresh = (Allocation){0, geometry.footer_y, ui_px(width, 360, 48), geometry.footer_height};
    int exit_width = exit_frame_width + margin;
    geometry.exit = (Allocation){width - exit_width, geometry.footer_y, exit_width, geometry.footer_height};
    int icon_width = ui_px(width, 44, 20), icon_height = ui_px(width, 22, 10);
    geometry.battery_icon = (Allocation){width - margin - icon_width,
        (geometry.status_height - icon_height) / 2, icon_width, icon_height};
    geometry.battery = (Allocation){geometry.battery_icon.x - ui_px(width, 8, 4) - battery_width,
        (geometry.status_height - battery_height) / 2, battery_width, battery_height};
    return geometry;
}

static void place_menu_child(App *app, Widget *widget, Allocation rect)
{
    api.gtk_fixed_move(app->menu_body, widget, rect.x, rect.y);
    api.gtk_widget_set_size_request(widget, rect.width, rect.height);
}

static void layout_main_menu(App *app)
{
    int width = app->viewport_width, height = app->viewport_height;
    int font = ui_px(width, 38, 20);
    int note_font = ui_px(width, 30, 16);
    int border = ui_px(width, 2, 1);
    Widget *actions[] = {app->actions[1], app->actions[0], app->menu_brightness, app->actions[2]};
    MenuGeometry geometry = main_menu_geometry(width, height, 4, 0, 0, 0,
        menu_exit_frame_width(width, 0), 0, 0);
    if (!app->menu_body) {
        app->menu_geometry = geometry;
        api.gtk_widget_set_size_request(app->menu, width, geometry.total_height);
        return;
    }
    for (int i = 0; i < 4; ++i) style_button(actions[i], font, false, 0, 255, 0);
    style_button(app->menu_close, font, false, 0, 255, 0);
    style_button(app->menu_refresh, font, false, 0, 255, ui_px(width, 1, 1));
    style_button(app->menu_exit, font, false, 0, 255, border);
    style_label(app->battery_label, note_font, false, 85);

    Requisition close = ui_measure_text(api.gtk_bin_get_child(app->menu_close), "收起", 0);
    Requisition battery = ui_measure_text(app->battery_label, "电量 100%", 0);
    Requisition unknown = ui_measure_text(app->battery_label, "电量 —", 0);
    battery.width = menu_max(battery.width, unknown.width);
    battery.height = menu_max(battery.height, unknown.height);
    Widget *toolbar = api.gtk_bin_get_child(app->actions[2]);
    Requisition three_chars = ui_measure_text(toolbar, "隐藏底", 0);
    int padding = font / 3;
    int columns = width / 4 >= three_chars.width + 2 * padding ? 4 : 2;
    int action_text_width = width / columns - 2 * padding;
    int action_height = 0;
    const char *const texts[] = {"目录", "书架", "亮度", "隐藏底栏", "恢复底栏"};
    for (int i = 0; i < 5; ++i) {
        Widget *label = api.gtk_bin_get_child(actions[i < 4 ? i : 3]);
        Requisition text = ui_measure_text(label, texts[i], action_text_width);
        action_height = menu_max(action_height, text.height);
    }
    Widget *exit_label = api.gtk_bin_get_child(app->menu_exit);
    Requisition exit = ui_measure_text(exit_label, "退出阅读", 0);
    int frame_width = menu_exit_frame_width(width, exit.width);
    exit = ui_measure_text(exit_label, "退出阅读", frame_width - 2 * padding);
    int refresh_margin = ui_px(width, 40, 8);
    Requisition refresh = ui_measure_text(api.gtk_bin_get_child(app->menu_refresh),
        "刷新本页", ui_px(width, 360, 48) - 2 * (padding + refresh_margin));
    geometry = main_menu_geometry(width, height, columns, menu_max(close.height, battery.height),
        action_height, menu_max(exit.height, refresh.height), frame_width,
        menu_max(battery.width, 1), menu_max(battery.height, note_font));
    app->menu_geometry = geometry;
    api.gtk_widget_set_size_request(app->menu, width, geometry.total_height);
    place_menu_child(app, app->menu_close, geometry.close);
    for (int i = 0; i < 4; ++i) place_menu_child(app, actions[i], geometry.actions[i]);
    place_menu_child(app, app->menu_refresh, geometry.refresh);
    place_menu_child(app, app->menu_exit, geometry.exit);
    int exit_padding = (geometry.footer_height - geometry.exit_frame_height) / 2;
    set_button_frame_insets(app->menu_refresh, refresh_margin, exit_padding, refresh_margin,
        geometry.footer_height - geometry.exit_frame_height - exit_padding);
    set_button_frame_insets(app->menu_exit, 0, exit_padding, geometry.exit.width - frame_width,
        geometry.footer_height - geometry.exit_frame_height - exit_padding);
    place_menu_child(app, app->battery_label, geometry.battery);
    place_menu_child(app, app->battery_icon, geometry.battery_icon);

    int row_y = geometry.status_height;
    int row = geometry.row_height;
    int inset = ui_px(width, 28, 10);
    place_menu_child(app, app->menu_lines[0], (Allocation){0, row_y - border, width, border});
    if (columns == 4) {
        place_menu_child(app, app->menu_lines[1], (Allocation){width / 4, row_y + inset, border, row - 2 * inset});
        place_menu_child(app, app->menu_lines[2], (Allocation){width / 2, row_y, border, row});
        place_menu_child(app, app->menu_lines[3], (Allocation){width * 3 / 4, row_y + inset, border, row - 2 * inset});
    } else {
        place_menu_child(app, app->menu_lines[1], (Allocation){width / 2, row_y + inset, border, row - 2 * inset});
        place_menu_child(app, app->menu_lines[2], (Allocation){0, row_y + row - border, width, border});
        place_menu_child(app, app->menu_lines[3], (Allocation){width / 2, row_y + row + inset, border, row - 2 * inset});
    }
    place_menu_child(app, app->menu_lines[4], (Allocation){0, row_y + geometry.main_height - border, width, border});
    place_menu_child(app, app->menu_lines[5], (Allocation){0, geometry.footer_y + geometry.footer_height,
        width, ui_px(width, 4, 2)});

    char message[224];
    snprintf(message, sizeof(message),
        "menu geometry width=%d height=%d status=%d main=%d columns=%d row=%d footer-y=%d footer-height=%d refresh-width=%d exit-x=%d",
        width, geometry.total_height, geometry.status_height, geometry.main_height, columns,
        row, geometry.footer_y, geometry.footer_height, geometry.refresh.width, geometry.exit.x);
    log_event(app, message);
    snprintf(message, sizeof(message), "battery badge x=%d y=%d width=%d height=%d",
        geometry.battery.x, geometry.battery.y, geometry.battery.width, geometry.battery.height);
    log_event(app, message);
    snprintf(message, sizeof(message), "battery icon x=%d y=%d width=%d height=%d",
        geometry.battery_icon.x, geometry.battery_icon.y, geometry.battery_icon.width, geometry.battery_icon.height);
    log_event(app, message);
}

static Bool on_battery_expose(Widget *widget, ExposeEvent *event, void *data)
{
    App *app = data;
    void *window = api.gtk_widget_get_window(widget);
    if (!window) return 0;
    void *gc = api.gdk_gc_new(window);
    if (!gc) return 0;
    if (event) api.gdk_gc_set_clip_rectangle(gc, &event->area);
    Allocation bounds;
    api.gtk_widget_get_allocation(widget, &bounds);
    int border = ui_px(app->viewport_width, 2, 1);
    int terminal = ui_px(app->viewport_width, 5, 2);
    int body = bounds.width - terminal;
    ui_fill_rectangle(window, gc, 255, (Allocation){0, 0, bounds.width, bounds.height});
    ui_draw_edges(window, gc, 0, (Allocation){0, 0, body, bounds.height}, border, UI_BORDER_ALL);
    ui_fill_rectangle(window, gc, 0, (Allocation){body, bounds.height / 3, terminal, bounds.height / 3});
    if (app->battery_percent > 0)
        ui_fill_rectangle(window, gc, 0, (Allocation){2 * border, 2 * border,
            (body - 4 * border) * app->battery_percent / 100, bounds.height - 4 * border});
    api.g_object_unref(gc);
    return 1;
}

static Bool on_menu_panel_pointer(Widget *widget, Event *event, void *data)
{
    (void)widget; (void)event; (void)data;
    return 1;
}

static void show_main_menu_widgets(App *app)
{
    refresh_battery_badge(app);
    api.gtk_widget_show_all(app->menu);
    raise_widget_window(app->menu);
}

static void show_menu(App *app)
{
    if (app->menu_open || app->error_visible) return;
    app->menu_open = true;
    reset_brightness(app);
    report_input_gate(app, INPUT_GATE_MENU);
    set_whisper_touch(app, false);
    suspend_fsr(app);
    apply_native_entry(app);
    api.gtk_event_box_set_above_child(app->reader_area, 1);
    set_actions(app);
    if (app->brightness_panel) api.gtk_widget_hide(app->brightness_panel);
    show_main_menu_widgets(app);
    log_event(app, "menu opened");
}

static void hide_menu(App *app)
{
    if (!app->menu_open) return;
    app->menu_open = false;
    reset_brightness(app);
    api.gtk_widget_hide(app->menu);
    if (app->brightness_panel) api.gtk_widget_hide(app->brightness_panel);
    api.gtk_event_box_set_above_child(app->reader_area, 0);
    if (!app->error_visible && app->focused) api.gtk_widget_grab_focus(app->view);
    apply_native_entry(app);
    log_event(app, "menu closed");
}

static void cancel_hold_timer(App *app)
{
    if (app->hold_timer) {
        api.g_source_remove(app->hold_timer);
        app->hold_timer = 0;
    }
}

static void clear_hotspot_touch(App *app)
{
    cancel_hold_timer(app);
    if (app->touch_press) api.gdk_event_free(app->touch_press);
    app->touch_press = NULL;
    app->touch_down = false;
    app->touch_forwarded = false;
    app->touch_dragged = false;
    app->touch_passthrough = false;
    app->touch_cancelled = false;
}

/* A gesture belongs to the document that received its initial press. */
static bool forward_pointer_event(App *app, Event *event, unsigned int epoch)
{
    if (!event || !app->focused || !app->loaded || epoch != app->document_epoch)
        return false;
    void *window = api.gtk_widget_get_window(app->view);
    if (!window) return false;
    Event *copy = api.gdk_event_copy(event);
    if (!copy) return false;
    PointerEvent *pointer = copy;
    void *old_window = pointer->window;
    pointer->window = api.g_object_ref(window);
    if (old_window) api.g_object_unref(old_window);
    double root_x, root_y;
    int origin_x = 0, origin_y = 0;
    if (api.gdk_event_get_root_coords(event, &root_x, &root_y) &&
        api.gdk_window_get_origin(window, &origin_x, &origin_y)) {
        pointer->x = root_x - origin_x;
        pointer->y = root_y - origin_y;
    }
    /* Direct widget event delivery bypasses our own sibling input window. */
    api.gtk_widget_event(app->view, copy);
    api.gdk_event_free(copy);
    return true;
}

static bool forward_initial_press(App *app)
{
    if (!app->touch_down || app->touch_forwarded || !app->touch_press)
        return app->touch_forwarded;
    app->touch_forwarded = true;
    unsigned int epoch = app->touch_epoch;
    if (!forward_pointer_event(app, app->touch_press, epoch)) {
        if (app->touch_down && app->touch_epoch == epoch)
            app->touch_forwarded = false;
        return false;
    }
    return true;
}

static Bool on_hotspot_hold(void *data)
{
    App *app = data;
    app->hold_timer = 0;
    if (app->touch_down && !app->touch_forwarded) {
        if (!native_hotspot_eligible(app, true)) {
            app->hotspot_wanted = false;
            app->touch_cancelled = true;
            return 0;
        }
        bool forwarded = forward_initial_press(app);
        log_event(app, forwarded ? "hotspot gesture=hold-forwarded" :
                                   "hotspot gesture=replay-unavailable");
    }
    return 0;
}

static bool hotspot_moved(App *app, const PointerEvent *event)
{
    double dx = event->x - app->touch_x;
    double dy = event->y - app->touch_y;
    return dx > HOTSPOT_DRAG_PIXELS || dx < -HOTSPOT_DRAG_PIXELS ||
           dy > HOTSPOT_DRAG_PIXELS || dy < -HOTSPOT_DRAG_PIXELS;
}

static Bool on_hotspot_press(Widget *widget, ButtonEvent *event, void *data)
{
    (void)widget;
    App *app = data;
    if (app->touch_down || event->pointer.type != GDK_BUTTON_PRESS) return 1;
    if (!app->hotspot_visible || app->menu_open) return 1;
    app->touch_down = true;
    app->touch_epoch = app->document_epoch;
    app->touch_x = event->pointer.x;
    app->touch_y = event->pointer.y;
    app->touch_time = event->pointer.time;
    app->touch_button = event->button;
    app->touch_press = api.gdk_event_copy((Event *)event);
    bool eligible = native_hotspot_eligible(app, true);
    if (!eligible) app->hotspot_wanted = false;
    if (event->button == 1 && eligible) {
        app->hold_timer = api.g_timeout_add(HOTSPOT_HOLD_MS, on_hotspot_hold, app);
    } else {
        /* A real overlay may appear between periodic checks. Pass that
         * first touch through normally, then unmap the stale hotspot. */
        app->touch_passthrough = true;
        forward_initial_press(app);
    }
    return 1;
}

static Bool on_hotspot_motion(Widget *widget, PointerEvent *event, void *data)
{
    (void)widget;
    App *app = data;
    if (!app->touch_down || app->touch_cancelled) return 1;
    if (!app->touch_forwarded && hotspot_moved(app, event)) {
        app->touch_dragged = true;
        cancel_hold_timer(app);
        if (!app->touch_passthrough && !native_hotspot_eligible(app, true)) {
            app->hotspot_wanted = false;
            app->touch_cancelled = true;
            return 1;
        }
        bool forwarded = forward_initial_press(app);
        log_event(app, forwarded ? "hotspot gesture=drag-forwarded" :
                                   "hotspot gesture=replay-unavailable");
    }
    if (app->touch_down && app->touch_forwarded)
        forward_pointer_event(app, (Event *)event, app->touch_epoch);
    return 1;
}

/* WebKit receives a replayed hold press later than the physical press.
 * Keep selection motion and release intact, but consume any click derived
 * from that replay in the same first-party document. The listener disarms
 * after the first click or the next event-loop task. */
static void guard_replayed_click(App *app)
{
    static const char script[] =
        "(function(){" OFFICIAL_JS_GUARD
        "var w=window,armed=true;"
        "function clear(){if(armed){armed=false;w.removeEventListener('click',block,true);}}"
        "function block(e){clear();e.preventDefault();"
        "if(e.stopImmediatePropagation)e.stopImmediatePropagation();else e.stopPropagation();}"
        "w.addEventListener('click',block,true);w.setTimeout(clear,0);})();";
    if (official_document(app))
        api.webkit_web_view_execute_script(app->view, script);
}

static Bool on_hotspot_release(Widget *widget, ButtonEvent *event, void *data)
{
    (void)widget;
    App *app = data;
    if (!app->touch_down || app->touch_button != event->button) return 1;
    uint32_t elapsed = event->pointer.time - app->touch_time;
    bool inside = event->pointer.x >= 0 && event->pointer.x < app->viewport_width &&
                  event->pointer.y >= 0 && event->pointer.y < app->viewport_height / 5;
    bool tap = event->button == 1 && inside && !app->touch_forwarded &&
               !app->touch_passthrough && !app->touch_cancelled &&
               !app->touch_dragged && !hotspot_moved(app, &event->pointer) &&
               elapsed < HOTSPOT_HOLD_MS && app->touch_epoch == app->document_epoch;
    cancel_hold_timer(app);
    if (tap && !native_hotspot_eligible(app, true)) {
        app->hotspot_wanted = false;
        app->touch_cancelled = true;
        tap = false;
    }
    if (!tap && !app->touch_cancelled) {
        if (!app->touch_forwarded) {
            bool forwarded = forward_initial_press(app);
            log_event(app, forwarded ? "hotspot gesture=release-forwarded" :
                                       "hotspot gesture=replay-unavailable");
        }
        if (app->touch_down && app->touch_forwarded) {
            if (event->button == 1 && !app->touch_passthrough &&
                app->touch_epoch == app->document_epoch)
                guard_replayed_click(app);
            forward_pointer_event(app, (Event *)event, app->touch_epoch);
        }
    }
    clear_hotspot_touch(app);
    apply_native_entry(app);
    if (tap) {
        log_event(app, "hotspot tap");
        show_menu(app);
    }
    return 1;
}

static Bool on_hotspot_grab_broken(Widget *widget, Event *event, void *data)
{
    (void)widget;
    (void)event;
    App *app = data;
    if (app->touch_down) {
        clear_hotspot_touch(app);
        apply_native_entry(app);
        log_event(app, "hotspot gesture=grab-broken");
    }
    return 0;
}

static void on_menu_handle(Widget *button, void *data)
{
    (void)button;
    App *app = data;
    log_event(app, "menu handle clicked");
    show_menu(app);
}

static Bool on_menu_press(Widget *button, Event *event, void *data)
{
    (void)event;
    App *app = data;
    if (app->brightness_open &&
        (button == app->brightness_minus || button == app->brightness_plus))
        cancel_quick_settings(app);
    log_event(app, button == app->menu_handle ? "menu handle press" : "menu button press");
    return 0; /* GtkButton's own click handling remains active. */
}

static void reset_document_for_load(App *app)
{
    ++app->document_epoch;
    app->loaded = false;
    app->reader_status_known = false;
    app->adapter_status_known = false;
    app->load_failed = false;
    app->committed = false;
    app->adapter_injected = false;
    clear_hotspot_touch(app);
    app->hotspot_wanted = false;
    hide_menu(app);
    apply_native_entry(app);
    set_whisper_touch(app, false);
    suspend_fsr(app);
    set_actions(app);
}

static void clear_refresh_retry(App *app)
{
    free(app->refresh_retry_uri);
    app->refresh_retry_uri = NULL;
}

static void refresh_current_page(App *app)
{
    bool reload;
    const char *uri = refresh_target(app, &reload);
    char *copy = uri ? strdup(uri) : NULL;
    if (!copy) {
        log_event(app, "load refresh-unavailable");
        set_refresh_action(app);
        return;
    }
    clear_refresh_retry(app);
    app->refresh_retry_uri = copy;
    app->load_deadline = api.g_get_monotonic_time() + LOAD_TIMEOUT_US;
    reset_document_for_load(app);
    log_event(app, "load user-refresh");
    if (reload) api.webkit_web_view_reload_bypass_cache(app->view);
    else api.webkit_web_view_load_uri(app->view, copy);
}

static void show_load_error(App *app, const char *diagnostic)
{
    if (app->error_visible) return;
    app->error_visible = true;
    app->loaded = false;
    app->load_failed = true;
    app->committed = false;
    app->adapter_injected = false;
    app->load_deadline = 0;
    clear_hotspot_touch(app);
    app->hotspot_wanted = false;
    hide_menu(app);
    apply_native_entry(app);
    set_whisper_touch(app, false);
    suspend_fsr(app);
    set_actions(app);
    log_event(app, diagnostic);
    api.webkit_web_view_stop_loading(app->view);
    api.gtk_widget_hide(app->layout);
    api.gtk_widget_show_all(app->error_panel);
    api.gtk_widget_grab_focus(app->error_retry);
}

static void start_site_load(App *app)
{
    app->error_visible = false;
    app->loaded = false;
    app->reader_status_known = false;
    app->adapter_status_known = false;
    app->load_failed = false;
    app->committed = false;
    app->adapter_injected = false;
    app->request_started = true;
    app->load_deadline = api.g_get_monotonic_time() + LOAD_TIMEOUT_US;
    clear_hotspot_touch(app);
    app->hotspot_wanted = false;
    api.gtk_widget_hide(app->error_panel);
    api.gtk_widget_show_all(app->reader_area);
    api.gtk_widget_show(app->layout);
    apply_native_entry(app);
    api.gtk_widget_grab_focus(app->view);
    api.webkit_web_view_load_uri(app->view,
        app->refresh_retry_uri ? app->refresh_retry_uri : SITE_URL);
}

static void on_error_action(Widget *button, void *data)
{
    App *app = data;
    if (button == app->error_retry) {
        log_event(app, "load user-retry");
        /* The failed WebView load has already been stopped. Cancel residual
         * Soup requests and idle connections while the error panel still
         * owns this attempt, keeping the session's CookieJar and TLS policy. */
        Object *session = api.webkit_get_default_session();
        if (session) {
            api.soup_session_abort(session);
            log_event(app, "load retry-session-aborted");
        }
        start_site_load(app);
        return;
    }
    if (button == app->error_compat) {
        log_event(app, "load user-compat-window");
        app->compat_requested = true;
    }
    if (app->running) api.gtk_main_quit();
}

static Bool on_reader_area_press(Widget *widget, Event *event, void *data)
{
    (void)widget;
    (void)event;
    App *app = data;
    if (!app->menu_open) return 0;
    log_event(app, "menu outside press");
    return 1;
}

static Bool on_reader_area_release(Widget *widget, Event *event, void *data)
{
    (void)widget;
    (void)event;
    App *app = data;
    if (!app->menu_open) return 0;
    log_event(app, "menu outside dismissed");
    hide_menu(app);
    return 1;
}

enum {
    BRIGHTNESS_READ,
    BRIGHTNESS_SET,
    BRIGHTNESS_STEP
};

typedef struct {
    int x, width, center_y, stroke, fill;
    int thumb_width, thumb_height, tick_y, minor_tick, major_tick, label_y;
} BrightnessTrack;

typedef struct {
    int margin, stroke, heavy, header, value, status, row, gap, footer;
    int back_width, side, slider_x, slider_width, slider_y, footer_y, panel;
    int exit_face_width, exit_face_height, exit_x, exit_width;
} BrightnessGeometry;

static bool valid_brightness_level(int level)
{
    return level >= FRONTLIGHT_MIN_LEVEL && level <= FRONTLIGHT_MAX_LEVEL;
}

static int larger(int a, int b)
{
    return a > b ? a : b;
}

static BrightnessGeometry brightness_geometry(int width)
{
    BrightnessGeometry g = {0};
    g.margin = ui_px(width, 40, 1);
    g.stroke = ui_px(width, 2, 1);
    g.heavy = ui_px(width, BRIGHTNESS_BOTTOM_HEIGHT, 2);
    g.header = ui_px(width, BRIGHTNESS_HEADER_HEIGHT, 48);
    g.value = ui_px(width, 144, 1);
    g.status = ui_px(width, BRIGHTNESS_NUMBER_HEIGHT, 1) - g.value;
    g.row = ui_px(width, BRIGHTNESS_TRACK_HEIGHT, 48);
    g.gap = ui_px(width, BRIGHTNESS_GAP_HEIGHT, 1);
    g.footer = ui_px(width, BRIGHTNESS_FOOTER_HEIGHT, 48);
    g.back_width = ui_px(width, 240, 48);
    g.side = ui_px(width, 120, 48);
    g.exit_face_width = ui_px(width, 280, 48);
    g.exit_face_height = ui_px(width, 88, 48);
    return g;
}

static void finish_brightness_geometry(BrightnessGeometry *g, int width)
{
    g->slider_x = g->margin + g->side + ui_px(width, 32, 1);
    g->slider_width = width - 2 * g->slider_x;
    g->slider_y = g->header + g->value + g->status;
    g->footer_y = g->slider_y + g->row + g->gap;
    g->panel = g->footer_y + g->footer + g->heavy;
    g->exit_width = g->margin + g->exit_face_width;
    g->exit_x = width - g->exit_width;
}

static BrightnessTrack brightness_track_geometry(int viewport, int width, int height)
{
    BrightnessTrack track = {0};
    int row = ui_px(viewport, BRIGHTNESS_TRACK_HEIGHT, 48);
    int offset = larger(0, (height - row) / 2);
    track.thumb_width = ui_px(viewport, 24, 2);
    track.thumb_height = ui_px(viewport, 64, 2);
    track.stroke = ui_px(viewport, 2, 1);
    track.fill = ui_px(viewport, 8, 2);
    track.x = (track.thumb_width + 1) / 2;
    track.width = width - 2 * track.x;
    track.center_y = offset + ui_px(viewport, 48, 1);
    track.tick_y = track.center_y + track.thumb_height / 2 + ui_px(viewport, 4, 1);
    track.minor_tick = ui_px(viewport, 12, 1);
    track.major_tick = ui_px(viewport, 24, 2);
    track.label_y = track.tick_y + track.major_tick + ui_px(viewport, 4, 1);
    return track;
}

static int brightness_track_x(BrightnessTrack track, int level)
{
    int range = FRONTLIGHT_MAX_LEVEL - FRONTLIGHT_MIN_LEVEL;
    return track.x + ((track.width - 1) * (level - FRONTLIGHT_MIN_LEVEL) + range / 2) / range;
}

static int brightness_position(double x, int width, int viewport)
{
    BrightnessTrack track = brightness_track_geometry(viewport, width,
        ui_px(viewport, BRIGHTNESS_TRACK_HEIGHT, 48));
    int range = FRONTLIGHT_MAX_LEVEL - FRONTLIGHT_MIN_LEVEL;
    if (track.width < 2 || x != x) return -1;
    if (x <= track.x) return FRONTLIGHT_MIN_LEVEL;
    if (x >= track.x + track.width - 1) return FRONTLIGHT_MAX_LEVEL;
    return FRONTLIGHT_MIN_LEVEL + (int)((x - track.x) * range / (track.width - 1) + 0.5);
}

/* The whole central row is an input target, while the e-ink track has a fine
 * rule, a bold applied/preview portion and one tick for every logical level. */
static Bool on_brightness_expose(Widget *widget, Event *event, void *data)
{
    (void)event;
    App *app = data;
    Allocation allocation = {0};
    api.gtk_widget_get_allocation(widget, &allocation);
    void *window = api.gtk_widget_get_window(widget);
    if (!window || allocation.width <= 0 || allocation.height <= 0) return 0;
    void *gc = api.gdk_gc_new(window);
    if (!gc) return 0;
    BrightnessTrack track = brightness_track_geometry(app->viewport_width,
        allocation.width, allocation.height);
    unsigned gray = app->brightness_known ? 0 : 153;
    ui_fill_rectangle(window, gc, 255, (Allocation){0, 0, allocation.width, allocation.height});
    ui_fill_rectangle(window, gc, gray, (Allocation){track.x, track.center_y - track.stroke / 2,
                                                    track.width, track.stroke});
    for (int level = FRONTLIGHT_MIN_LEVEL; level <= FRONTLIGHT_MAX_LEVEL; ++level) {
        int at = brightness_track_x(track, level);
        bool major = level == 0 || level == 12 || level == 24;
        ui_fill_rectangle(window, gc, gray, (Allocation){at - track.stroke / 2, track.tick_y,
            track.stroke, major ? track.major_tick : track.minor_tick});
        if (major) {
            char text[4];
            snprintf(text, sizeof(text), "%d", level);
            void *layout = ui_text_layout(widget, text, 0);
            if (layout) {
                int text_width = 0;
                api.pango_layout_get_pixel_size(layout, &text_width, NULL);
                int left = larger(0, at - text_width / 2);
                if (left + text_width > allocation.width)
                    left = larger(0, allocation.width - text_width);
                GdkColor ink = ui_gray(gray);
                api.gdk_gc_set_rgb_fg_color(gc, &ink);
                api.gdk_draw_layout(window, gc, left, track.label_y, layout);
                api.g_object_unref(layout);
            }
        }
    }
    if (app->brightness_known && valid_brightness_level(app->brightness_display)) {
        int marker = brightness_track_x(track, app->brightness_display);
        ui_fill_rectangle(window, gc, 0, (Allocation){track.x, track.center_y - track.fill / 2,
                                                      marker - track.x, track.fill});
        ui_fill_rectangle(window, gc, 0, (Allocation){marker - track.thumb_width / 2,
            track.center_y - track.thumb_height / 2, track.thumb_width, track.thumb_height});
    }
    api.g_object_unref(gc);
    return 1;
}

static void render_brightness(App *app)
{
    int number = app->brightness_known ? app->brightness_level : -1;
    int track = number;
    char status[160];
    if (app->brightness_dragging) {
        number = track = app->brightness_preview;
        snprintf(status, sizeof(status), "预览 %d · 松手应用", number);
    } else if (app->brightness_pending) {
        if (valid_brightness_level(app->brightness_target)) {
            track = app->brightness_target;
            snprintf(status, sizeof(status), "目标 %d · 回读中", track);
        } else {
            snprintf(status, sizeof(status), "读取中…");
        }
    } else if (app->brightness_known) {
        if (app->brightness_failed && valid_brightness_level(app->brightness_requested_level))
            snprintf(status, sizeof(status), "目标 %d · 系统回读 %d",
                     app->brightness_requested_level, number);
        else
            snprintf(status, sizeof(status), app->brightness_failed ? "系统回读 %d" : "已应用 %d", number);
    } else {
        snprintf(status, sizeof(status), "%s", app->options.mode == RUN_MODE_NORMAL ?
            "无法读取本机亮度\n可用 Kindle 快捷设置调节" : "无法读取本机亮度");
    }
    app->brightness_display = track;
    char markup[64];
    if (valid_brightness_level(number))
        snprintf(markup, sizeof(markup), app->brightness_dragging ? "<u>%d / %d</u>" : "%d / %d",
                 number, FRONTLIGHT_MAX_LEVEL);
    else
        snprintf(markup, sizeof(markup), "<span foreground='#999999'>—</span>");
    api.gtk_label_set_markup(app->brightness_label, markup);
    api.gtk_label_set_text(app->brightness_status, status);
    api.gtk_widget_queue_draw(app->brightness_track);
    bool adjustable = app->brightness_known && !app->brightness_dragging &&
                      valid_brightness_level(app->brightness_target);
    api.gtk_widget_set_sensitive(app->brightness_minus,
        adjustable && app->brightness_target > FRONTLIGHT_MIN_LEVEL);
    api.gtk_widget_set_sensitive(app->brightness_plus,
        adjustable && app->brightness_target < FRONTLIGHT_MAX_LEVEL);
}

static unsigned int next_brightness_token(App *app)
{
    if (++app->brightness_token == 0) ++app->brightness_token;
    return app->brightness_token;
}

static void show_brightness(App *app)
{
    if (!app->menu_open || app->brightness_open) return;
    app->brightness_open = true;
    app->brightness_dragging = false;
    app->brightness_known = false;
    app->brightness_failed = false;
    app->brightness_target = -1;
    app->brightness_requested_level = -1;
    if (!app->frontlight) app->frontlight = frontlight_async_new();
    app->brightness_latest_token = next_brightness_token(app);
    app->brightness_request_kind = BRIGHTNESS_READ;
    app->brightness_pending = app->frontlight &&
        frontlight_async_read(app->frontlight, app->brightness_latest_token);
    render_brightness(app);
    api.gtk_widget_hide(app->menu);
    api.gtk_widget_show_all(app->brightness_panel);
    raise_widget_window(app->brightness_panel);
    log_event(app, "brightness opened");
    log_event(app, app->brightness_pending ? "brightness read queued" : "brightness unavailable");
    request_quick_settings(app);
}

static void poll_brightness(App *app)
{
    if (!app->brightness_open || !app->frontlight) return;
    FrontlightAsyncResult result;
    while (frontlight_async_poll(app->frontlight, &result)) {
        if (result.token != app->brightness_latest_token) continue;
        app->brightness_pending = false;
        app->brightness_failed = result.result != FRONTLIGHT_OK;
        app->brightness_known = (result.result == FRONTLIGHT_OK ||
                                  result.result == FRONTLIGHT_DIFFERENT) &&
                                 valid_brightness_level(result.actual);
        char message[96];
        const char *outcome = result.result == FRONTLIGHT_OK ? "accepted" : "unavailable";
        if (app->brightness_request_kind == BRIGHTNESS_STEP)
            snprintf(message, sizeof(message), "brightness step=%s result=%s",
                     app->brightness_request_direction < 0 ? "decrease" : "increase", outcome);
        else if (app->brightness_request_kind == BRIGHTNESS_SET)
            snprintf(message, sizeof(message), "brightness target=%d result=%s",
                     app->brightness_target, outcome);
        else
            snprintf(message, sizeof(message), "brightness read result=%s", outcome);
        log_event(app, message);
        if (app->brightness_known) {
            app->brightness_level = result.actual;
            app->brightness_target = result.actual;
            snprintf(message, sizeof(message), "brightness level=%d", result.actual);
            log_event(app, message);
        } else {
            app->brightness_target = -1;
            log_event(app, "brightness unavailable");
        }
        render_brightness(app);
    }
}

static void queue_brightness(App *app, int target, int direction)
{
    if (!app->brightness_open || !app->frontlight || !valid_brightness_level(target)) return;
    app->brightness_requested_level = target;
    unsigned int token = next_brightness_token(app);
    int queued = direction ? frontlight_async_step(app->frontlight, direction, token) :
                             frontlight_async_set(app->frontlight, target, token);
    if (!queued) {
        log_event(app, "brightness request unavailable");
        app->brightness_failed = true;
        render_brightness(app);
        return;
    }
    app->brightness_latest_token = token;
    app->brightness_target = target;
    app->brightness_pending = true;
    app->brightness_failed = false;
    app->brightness_request_kind = direction ? BRIGHTNESS_STEP : BRIGHTNESS_SET;
    app->brightness_request_direction = direction;
    char message[96];
    if (direction)
        snprintf(message, sizeof(message), "brightness step=%s queued target=%d",
                 direction < 0 ? "decrease" : "increase", target);
    else
        snprintf(message, sizeof(message), "brightness target=%d queued", target);
    log_event(app, message);
    render_brightness(app);
}

static void on_brightness_action(Widget *button, void *data)
{
    App *app = data;
    if (!app->menu_open || !app->brightness_open) return;
    if (button == app->brightness_back) {
        reset_brightness(app);
        api.gtk_widget_hide(app->brightness_panel);
        set_actions(app);
        show_main_menu_widgets(app);
        log_event(app, "brightness back");
        return;
    }
    if (button == app->brightness_exit) {
        hide_menu(app);
        if (app->running) {
            log_event(app, "menu exit clicked");
            api.gtk_main_quit();
        }
        return;
    }
    int direction = button == app->brightness_minus ? -1 :
                    button == app->brightness_plus ? 1 : 0;
    int target = app->brightness_target + direction;
    if (direction) cancel_quick_settings(app);
    if (!direction || !app->brightness_known || app->brightness_dragging ||
        !valid_brightness_level(target)) return;
    queue_brightness(app, target, direction);
}

static int brightness_track_position(App *app, double x)
{
    Allocation allocation = {0};
    api.gtk_widget_get_allocation(app->brightness_track, &allocation);
    return brightness_position(x, allocation.width, app->viewport_width);
}

static Bool on_brightness_press(Widget *widget, ButtonEvent *event, void *data)
{
    (void)widget;
    App *app = data;
    if (app->menu_open && app->brightness_open &&
        event->pointer.type == GDK_BUTTON_PRESS && event->button == 1) {
        cancel_quick_settings(app);
        if (!app->brightness_known) return 1;
        int target = brightness_track_position(app, event->pointer.x);
        if (valid_brightness_level(target)) {
            app->brightness_dragging = true;
            app->brightness_preview = target;
            render_brightness(app);
        }
    }
    return 1;
}

static Bool on_brightness_motion(Widget *widget, PointerEvent *event, void *data)
{
    (void)widget;
    App *app = data;
    if (app->menu_open && app->brightness_open && app->brightness_dragging) {
        int target = brightness_track_position(app, event->x);
        if (valid_brightness_level(target) && target != app->brightness_preview) {
            app->brightness_preview = target;
            render_brightness(app);
        }
    }
    return 1;
}

static Bool on_brightness_release(Widget *widget, ButtonEvent *event, void *data)
{
    (void)widget;
    App *app = data;
    if (!app->menu_open || !app->brightness_open || !app->brightness_dragging ||
        event->button != 1) return 1;
    app->brightness_dragging = false;
    int target = brightness_track_position(app, event->pointer.x);
    if (valid_brightness_level(target)) queue_brightness(app, target, 0);
    else render_brightness(app);
    return 1;
}

static Bool on_brightness_grab_broken(Widget *widget, Event *event, void *data)
{
    (void)widget;
    (void)event;
    App *app = data;
    if (app->brightness_dragging) {
        app->brightness_dragging = false;
        if (app->brightness_open) render_brightness(app);
    }
    return 0;
}

static void place_brightness_widget(App *app, Widget *widget, int x, int y,
                                    int width, int height)
{
    api.gtk_widget_set_size_request(widget, width, height);
    api.gtk_fixed_move(app->brightness_layout, widget, x, y);
}

static void size_brightness_layout(App *app, int width)
{
    if (!app->brightness_layout) return;
    BrightnessGeometry g = brightness_geometry(width);
    int button_font = ui_px(width, 38, 20);
    int title_font = ui_px(width, 48, 20);
    int status_font = ui_px(width, 30, 16);
    int padding = ui_px(width, 32, 1);

    style_button(app->brightness_back, button_font, false, 0, 255, 0);
    style_button(app->brightness_minus, title_font, true, 0, 255, g.stroke);
    style_button(app->brightness_plus, title_font, true, 0, 255, g.stroke);
    style_button(app->brightness_exit, button_font, false, 0, 255, g.stroke);
    style_label(app->brightness_title, title_font, true, 0);
    style_label(app->brightness_label, ui_px(width, 112, 1), true, 0);
    style_label(app->brightness_status, status_font, false, 85);
    style_label(app->brightness_track, status_font, false, 85);

    Requisition back = ui_measure_text(api.gtk_bin_get_child(app->brightness_back), "‹ 返回", g.back_width);
    Requisition title = ui_measure_text(app->brightness_title, "亮度", 0);
    Requisition number = ui_measure_text(app->brightness_label, "24 / 24", width - 2 * g.margin);
    Requisition status = ui_measure_text(app->brightness_status,
        "无法读取本机亮度\n可用 Kindle 快捷设置调节", width - 2 * g.margin);
    Requisition minus = ui_measure_text(api.gtk_bin_get_child(app->brightness_minus), "−", 0);
    Requisition plus = ui_measure_text(api.gtk_bin_get_child(app->brightness_plus), "＋", 0);
    Requisition exit = ui_measure_text(api.gtk_bin_get_child(app->brightness_exit), "退出阅读", 0);
    Requisition tick = ui_measure_text(app->brightness_track, "24", 0);

    g.header = larger(g.header, larger(back.height, title.height) + padding);
    g.value = larger(g.value, number.height);
    g.status = larger(g.status, status.height);
    g.side = larger(g.side, larger(minus.height, plus.height) + padding);
    g.row = larger(g.row, g.side + padding);
    g.row = larger(g.row, ui_px(width, 116, 1) + tick.height);
    g.exit_face_width = larger(g.exit_face_width, exit.width + ui_px(width, 64, 1));
    if (g.exit_face_width > width - g.margin) g.exit_face_width = width - g.margin;
    g.exit_face_height = larger(g.exit_face_height, exit.height + padding);
    g.footer = larger(g.footer, g.exit_face_height + ui_px(width, 24, 1));
    finish_brightness_geometry(&g, width);

    api.gtk_widget_set_size_request(app->brightness_panel, width, g.panel);
    int number_width = width - 2 * g.margin;
    place_brightness_widget(app, app->brightness_back, 0, 0, g.back_width, g.header);
    place_brightness_widget(app, app->brightness_title, g.back_width, 0,
                            width - 2 * g.back_width, g.header);
    place_brightness_widget(app, app->brightness_label, g.margin, g.header,
                            number_width, g.value);
    place_brightness_widget(app, app->brightness_status, g.margin, g.header + g.value,
                            number_width, g.status);
    int button_y = g.slider_y + (g.row - g.side) / 2;
    place_brightness_widget(app, app->brightness_minus, g.margin, button_y, g.side, g.side);
    place_brightness_widget(app, app->brightness_plus, width - g.margin - g.side,
                            button_y, g.side, g.side);
    place_brightness_widget(app, app->brightness_track, g.slider_x, g.slider_y,
                            g.slider_width, g.row);
    place_brightness_widget(app, app->brightness_exit, g.exit_x, g.footer_y,
                            g.exit_width, g.footer);
    int top_inset = (g.footer - g.exit_face_height) / 2;
    set_button_frame_insets(app->brightness_exit, 0, top_inset, g.margin,
                            g.footer - g.exit_face_height - top_inset);
    place_brightness_widget(app, app->brightness_header_rule, 0, g.header - g.stroke,
                            width, g.stroke);
    place_brightness_widget(app, app->brightness_footer_rule, 0, g.footer_y - g.stroke,
                            width, g.stroke);
    place_brightness_widget(app, app->brightness_bottom_rule, 0, g.panel - g.heavy,
                            width, g.heavy);

    BrightnessTrack track = brightness_track_geometry(width, g.slider_width, g.row);
    char geometry[384];
    snprintf(geometry, sizeof(geometry),
        "brightness geometry panel=%d header=%d value=%d status=%d slider_x=%d slider_y=%d slider_w=%d slider_h=%d minus_x=%d minus_y=%d side=%d plus_x=%d footer_y=%d exit_x=%d exit_w=%d",
        g.panel, g.header, g.value, g.status, g.slider_x, g.slider_y, g.slider_width, g.row,
        g.margin, button_y, g.side, width - g.margin - g.side, g.footer_y, g.exit_x, g.exit_width);
    log_event(app, geometry);
    snprintf(geometry, sizeof(geometry),
        "brightness track geometry track_x=%d track_w=%d line_y=%d stroke=%d fill=%d thumb_w=%d thumb_h=%d tick_y=%d minor_tick=%d major_tick=%d label_y=%d",
        track.x, track.width, track.center_y, track.stroke, track.fill, track.thumb_width,
        track.thumb_height, track.tick_y, track.minor_tick, track.major_tick, track.label_y);
    log_event(app, geometry);
}

static bool build_brightness_panel(App *app)
{
    app->brightness_panel = api.gtk_event_box_new();
    app->brightness_layout = api.gtk_fixed_new();
    app->brightness_title = api.gtk_label_new("亮度");
    app->brightness_label = api.gtk_label_new("—");
    app->brightness_status = api.gtk_label_new("读取中…");
    app->brightness_track = api.gtk_drawing_area_new();
    app->brightness_back = api.gtk_button_new_with_label("‹ 返回");
    app->brightness_minus = api.gtk_button_new_with_label("−");
    app->brightness_plus = api.gtk_button_new_with_label("＋");
    app->brightness_exit = api.gtk_button_new_with_label("退出阅读");
    app->brightness_header_rule = ui_line(0);
    app->brightness_footer_rule = ui_line(0);
    app->brightness_bottom_rule = ui_line(0);
    if (!app->brightness_panel || !app->brightness_layout || !app->brightness_title ||
        !app->brightness_label || !app->brightness_status || !app->brightness_track ||
        !app->brightness_back || !app->brightness_minus || !app->brightness_plus ||
        !app->brightness_exit || !app->brightness_header_rule ||
        !app->brightness_footer_rule || !app->brightness_bottom_rule) return false;

    api.gtk_event_box_set_visible_window(app->brightness_panel, 1);
    style_surface(app->brightness_panel, 255);
    api.gtk_misc_set_alignment(app->brightness_title, 0.5, 0.5);
    api.gtk_misc_set_alignment(app->brightness_label, 0.5, 0.5);
    api.gtk_misc_set_alignment(app->brightness_status, 0.5, 0.5);
    api.gtk_label_set_justify(app->brightness_status, 2); /* GTK_JUSTIFY_CENTER */
    /* The status fits the supported widths and uses explicit newlines when
     * needed. GTK2 wrapped labels otherwise claim a left-aligned full line. */
    api.gtk_container_add(app->brightness_panel, app->brightness_layout);
    api.gtk_layout_put(app->layout, app->brightness_panel, 0, 0);
    Widget *const widgets[] = {
        app->brightness_title, app->brightness_label, app->brightness_status,
        app->brightness_track, app->brightness_back, app->brightness_minus,
        app->brightness_plus, app->brightness_exit, app->brightness_header_rule,
        app->brightness_footer_rule, app->brightness_bottom_rule
    };
    for (size_t i = 0; i < sizeof(widgets) / sizeof(widgets[0]); ++i)
        api.gtk_fixed_put(app->brightness_layout, widgets[i], 0, 0);

    api.gtk_widget_add_events(app->brightness_track, GDK_BUTTON_PRESS_MASK |
                              GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK);
    Widget *const buttons[] = {
        app->brightness_back, app->brightness_minus, app->brightness_plus, app->brightness_exit
    };
    for (size_t i = 0; i < sizeof(buttons) / sizeof(buttons[0]); ++i) {
        CONNECT(buttons[i], "button-press-event", on_menu_press, app);
        CONNECT(buttons[i], "clicked", on_brightness_action, app);
    }
    CONNECT(app->brightness_track, "expose-event", on_brightness_expose, app);
    CONNECT(app->brightness_track, "button-press-event", on_brightness_press, app);
    CONNECT(app->brightness_track, "motion-notify-event", on_brightness_motion, app);
    CONNECT(app->brightness_track, "button-release-event", on_brightness_release, app);
    CONNECT(app->brightness_track, "grab-broken-event", on_brightness_grab_broken, app);
    return true;
}

/* The error body scrolls independently from the fixed, right-aligned exit.
 * A narrow or enlarged text layout never pushes the exit below the screen. */
static void size_error_layout(App *app, int width, int height)
{
    if (!app->error_body_alignment || width <= 0 || height <= 0 ||
        (app->error_width == width && app->error_height == height)) return;
    app->error_width = width;
    app->error_height = height;

    int margin = ui_px(width, 96, 1);
    int body_width = width - 2 * margin;
    int stroke = ui_px(width, 2, 1);
    int padding = ui_px(width, 32, 1);
    int title_gap = ui_px(width, 16, 1);
    int rule_height = ui_px(width, 4, 2);
    int info_gap = ui_px(width, 32, 1);
    int note_top = ui_px(width, 24, 1);
    int note_indent = ui_px(width, 24, 1);
    int note_bottom = ui_px(width, 48, 1);
    int buttons_gap = ui_px(width, 24, 1);
    int top = (height * 22 + 50) / 100;
    int exit_width = ui_px(width, 320, 48);
    int font_button = ui_px(width, 38, 20);

    style_label(app->error_title, ui_px(width, 48, 20), true, 0);
    style_label(app->error_info, ui_px(width, 34, 16), false, 0);
    style_label(app->error_note, ui_px(width, 30, 16), false, 85);
    style_button(app->error_retry, font_button, false, 255, 0, 0);
    style_button(app->error_compat, font_button, false, 0, 255, stroke);
    style_button(app->error_exit, font_button, false, 0, 255, stroke);

    Requisition title = ui_measure_text(app->error_title, "页面没有打开", body_width);
    Requisition info = ui_measure_text(app->error_info, "微信读书未能载入。", body_width);
    Requisition note = ui_measure_text(app->error_note,
        "请确认 Wi-Fi 已连接、信号稳定后重试", body_width - stroke - note_indent);
    Requisition retry = ui_measure_text(api.gtk_bin_get_child(app->error_retry), "重试", body_width);
    Requisition compat = ui_measure_text(api.gtk_bin_get_child(app->error_compat),
        "使用系统兼容窗口", body_width);
    Requisition exit = ui_measure_text(api.gtk_bin_get_child(app->error_exit), "退出阅读", exit_width);

    int title_height = larger(ui_px(width, 60, 1), title.height);
    int info_height = larger(ui_px(width, 55, 1), info.height);
    int note_height = larger(ui_px(width, 48, 1), note.height);
    int retry_height = larger(ui_px(width, ERROR_BUTTON_HEIGHT, 48), retry.height + padding);
    int compat_height = larger(ui_px(width, ERROR_BUTTON_HEIGHT, 48), compat.height + padding);
    int exit_height = larger(ui_px(width, 112, 48), exit.height + padding);
    exit_width = larger(exit_width, exit.width + ui_px(width, 64, 1));
    if (exit_width > body_width) exit_width = body_width;

    api.gtk_alignment_set_padding(app->error_body_alignment, 0, 0, margin, margin);
    api.gtk_alignment_set_padding(app->error_footer_alignment, 0, margin, margin, margin);
    api.gtk_widget_set_size_request(app->error_top_space, -1, top);
    api.gtk_widget_set_size_request(app->error_title, -1, title_height);
    api.gtk_widget_set_size_request(app->error_title_gap, -1, title_gap);
    api.gtk_widget_set_size_request(app->error_rule, ui_px(width, 96, 1), rule_height);
    api.gtk_widget_set_size_request(app->error_info_gap, -1, info_gap);
    api.gtk_widget_set_size_request(app->error_info, -1, info_height);
    api.gtk_widget_set_size_request(app->error_note_top_gap, -1, note_top);
    api.gtk_widget_set_size_request(app->error_note_line, stroke, note_height);
    api.gtk_widget_set_size_request(app->error_note_gap, note_indent, 1);
    api.gtk_widget_set_size_request(app->error_note, -1, note_height);
    api.gtk_widget_set_size_request(app->error_note_bottom_gap, -1, note_bottom);
    api.gtk_widget_set_size_request(app->error_retry, -1, retry_height);
    api.gtk_widget_set_size_request(app->error_buttons_gap, -1, buttons_gap);
    api.gtk_widget_set_size_request(app->error_compat, -1, compat_height);
    api.gtk_widget_set_size_request(app->error_bottom_space, -1, ui_px(width, 160, 1));
    api.gtk_widget_set_size_request(app->error_exit, exit_width, exit_height);

    int retry_y = top + title_height + title_gap + rule_height + info_gap + info_height +
                  note_top + note_height + note_bottom;
    char geometry[384];
    snprintf(geometry, sizeof(geometry),
        "error geometry margin=%d top=%d body_w=%d retry_y=%d retry_h=%d compat_y=%d compat_h=%d exit_x=%d exit_y=%d exit_w=%d exit_h=%d",
        margin, top, body_width, retry_y, retry_height, retry_y + retry_height + buttons_gap,
        compat_height, width - margin - exit_width, height - margin - exit_height,
        exit_width, exit_height);
    log_event(app, geometry);
}

static void on_error_size(Widget *widget, Allocation *allocation, void *data)
{
    (void)widget;
    size_error_layout(data, allocation->width, allocation->height);
}

static bool build_error_panel(App *app, int width, int height)
{
    Widget *root = api.gtk_vbox_new(0, 0);
    Widget *scroll = api.gtk_scrolled_window_new(NULL, NULL);
    Widget *body = api.gtk_vbox_new(0, 0);
    Widget *rule_alignment = api.gtk_alignment_new(0, 0, 0, 0);
    Widget *note_row = api.gtk_hbox_new(0, 0);
    app->error_body_alignment = api.gtk_alignment_new(0, 0, 1, 0);
    app->error_footer_alignment = api.gtk_alignment_new(1, 0, 0, 0);
    app->error_top_space = ui_line(255);
    app->error_title = api.gtk_label_new("页面没有打开");
    app->error_rule = ui_line(0);
    app->error_info = api.gtk_label_new("微信读书未能载入。");
    app->error_note = api.gtk_label_new("请确认 Wi-Fi 已连接、信号稳定后重试");
    app->error_note_line = ui_line(0);
    app->error_note_gap = ui_line(255);
    app->error_title_gap = ui_line(255);
    app->error_info_gap = ui_line(255);
    app->error_note_top_gap = ui_line(255);
    app->error_note_bottom_gap = ui_line(255);
    app->error_buttons_gap = ui_line(255);
    app->error_bottom_space = ui_line(255);
    app->error_retry = api.gtk_button_new_with_label("重试");
    app->error_compat = api.gtk_button_new_with_label("使用系统兼容窗口");
    app->error_exit = api.gtk_button_new_with_label("退出阅读");
    Widget *const required[] = {root, scroll, body, rule_alignment, note_row,
        app->error_body_alignment, app->error_footer_alignment, app->error_top_space,
        app->error_title, app->error_rule, app->error_info, app->error_note, app->error_note_line,
        app->error_note_gap, app->error_title_gap, app->error_info_gap, app->error_note_top_gap,
        app->error_note_bottom_gap, app->error_buttons_gap, app->error_bottom_space,
        app->error_retry, app->error_compat, app->error_exit};
    for (size_t i = 0; i < sizeof(required) / sizeof(required[0]); ++i)
        if (!required[i]) return false;

    api.gtk_event_box_set_visible_window(app->error_panel, 1);
    style_surface(app->error_panel, 255);
    style_surface(scroll, 255);
    api.gtk_container_add(app->error_panel, root);
    api.gtk_box_pack_start(app->content_box, app->error_panel, 1, 1, 0);
    api.gtk_box_pack_start(root, scroll, 1, 1, 0);
    api.gtk_box_pack_start(root, app->error_footer_alignment, 0, 1, 0);
    enum { POLICY_AUTOMATIC = 1, POLICY_NEVER = 2 };
    api.gtk_scrolled_window_set_policy(scroll, POLICY_NEVER, POLICY_AUTOMATIC);
    api.gtk_scrolled_window_set_shadow_type(scroll, 0); /* GTK_SHADOW_NONE */
    api.gtk_scrolled_window_add_with_viewport(scroll, app->error_body_alignment);
    Widget *viewport = api.gtk_bin_get_child(scroll);
    if (viewport) {
        api.gtk_viewport_set_shadow_type(viewport, 0);
        style_surface(viewport, 255);
    }
    api.gtk_container_add(app->error_body_alignment, body);
    api.gtk_container_add(rule_alignment, app->error_rule);
    api.gtk_container_add(app->error_footer_alignment, app->error_exit);

    Widget *const labels[] = {app->error_title, app->error_info, app->error_note};
    for (size_t i = 0; i < sizeof(labels) / sizeof(labels[0]); ++i) {
        api.gtk_misc_set_alignment(labels[i], 0, 0.5);
        api.gtk_label_set_line_wrap(labels[i], 1);
    }
    api.gtk_box_pack_start(note_row, app->error_note_line, 0, 1, 0);
    api.gtk_box_pack_start(note_row, app->error_note_gap, 0, 1, 0);
    api.gtk_box_pack_start(note_row, app->error_note, 1, 1, 0);
    Widget *const sections[] = {app->error_top_space, app->error_title, app->error_title_gap,
        rule_alignment, app->error_info_gap, app->error_info, app->error_note_top_gap,
        note_row, app->error_note_bottom_gap, app->error_retry, app->error_buttons_gap,
        app->error_compat, app->error_bottom_space};
    for (size_t i = 0; i < sizeof(sections) / sizeof(sections[0]); ++i)
        api.gtk_box_pack_start(body, sections[i], 0, 1, 0);
    CONNECT(app->error_retry, "clicked", on_error_action, app);
    CONNECT(app->error_compat, "clicked", on_error_action, app);
    CONNECT(app->error_exit, "clicked", on_error_action, app);
    size_error_layout(app, width, height);
    CONNECT(app->error_panel, "size-allocate", on_error_size, app);
    return true;
}

static void on_menu_action(Widget *button, void *data)
{
    App *app = data;
    if (!app->menu_open || app->brightness_open) return;
    if (button == app->menu_brightness) {
        show_brightness(app);
        return;
    }
    if (app->menu_refresh && button == app->menu_refresh) {
        refresh_current_page(app);
        return;
    }
    hide_menu(app);
    if (button == app->menu_close) {
        log_event(app, "menu collapse clicked");
        return;
    }
    for (unsigned int i = 0; i < 3; ++i) {
        if (button == app->actions[i]) {
            perform_action(app, i);
            return;
        }
    }
    if (button == app->menu_exit && app->running) {
        log_event(app, "menu exit clicked");
        api.gtk_main_quit();
    }
}

static Bool on_focus_in(Widget *widget, Event *event, void *data)
{
    (void)widget;
    (void)event;
    App *app = data;
    if (!app->focused) refresh_preference_after_focus(app, true);
    app->focused = true;
    log_event(app, "focus in");
    return 0;
}

static Bool on_focus_out(Widget *widget, Event *event, void *data)
{
    (void)widget;
    (void)event;
    App *app = data;
    if (app->focused) refresh_preference_after_focus(app, false);
    app->focused = false;
    clear_hotspot_touch(app);
    app->hotspot_wanted = false;
    apply_native_entry(app);
    log_event(app, "focus out");
    report_input_gate(app, INPUT_GATE_UNFOCUSED);
    set_whisper_touch(app, false);
    suspend_fsr(app);
    memset(app->keys, 0, sizeof(app->keys));
    hide_menu(app);
    return 0;
}

static int key_direction(const KeyEvent *event)
{
    if (event->keyval == GDK_PAGE_UP) return 0;
    if (event->keyval == GDK_PAGE_DOWN) return 1;
    return -1;
}

static Bool on_key_press(Widget *widget, KeyEvent *event, void *data)
{
    (void)widget;
    App *app = data;
    int direction = key_direction(event);
    if (direction < 0) return 0;
    KeyState *key = &app->keys[direction];
    int page_direction = direction == 0 ? -1 : 1;
    PagePressPreference preference = PAGEPRESS_PREFERENCE_UNKNOWN;
    if (app->options.mapped_input) {
        preference = read_pagepress_preference(app);
        report_preference(app, preference);
        if (preference != PAGEPRESS_PREFERENCE_ENABLED) suspend_fsr(app);
        if (preference == PAGEPRESS_PREFERENCE_DISABLED) set_whisper_touch(app, false);
    }
    if (app->options.mapped_input &&
        fsr_input_block_system_key(app->fsr, page_direction, 1)) {
        memset(key, 0, sizeof(*key));
        return 1;
    }

    if (!key_press(key, event->time))
        return key->owned || app->menu_open;

    bool mapped = false;
    if (app->options.mapped_input) {
        bool awake = awake_for_mapping(app);
        bool turn_ready = app->focused && !app->menu_open && awake && reader_can_turn(app);
        InputGate gate = mapping_gate(app, awake, turn_ready, preference);
        report_input_gate(app, gate);
        mapped = gate == INPUT_GATE_READY;
    }
    key->owned = app->menu_open || mapped;
    if (app->focused && !app->menu_open) {
        const char *source = mapped ? "x11-mapped" :
            (app->options.mapped_input ? "x11-pass-through" : "x11-system");
        log_direction(app, page_direction, source);
    }
    if (mapped)
        perform_action(app, (unsigned int)direction + 3);
    return key->owned;
}

static Bool on_key_release(Widget *widget, KeyEvent *event, void *data)
{
    (void)widget;
    App *app = data;
    int direction = key_direction(event);
    if (direction < 0) return 0;
    KeyState *key = &app->keys[direction];
    if (app->options.mapped_input &&
        fsr_input_block_system_key(app->fsr, direction == 0 ? -1 : 1, 0)) {
        memset(key, 0, sizeof(*key));
        return 1;
    }
    key_release(key, event->time);
    return key->owned || app->menu_open;
}

static Bool on_navigation(Widget *view, void *frame, void *request,
                          void *action, void *decision, void *data)
{
    (void)view;
    App *app = data;
    const char *uri = api.webkit_network_request_get_uri(request);
    bool main = main_frame(app, frame);
    bool allowed = main ? is_https(uri) : is_safe_subresource(uri);
    if (allowed) {
        if (main && app->refresh_retry_uri) {
            int reason = action ? api.webkit_web_navigation_action_get_reason(action) :
                                  WEBKIT_NAVIGATION_OTHER;
            if (app->committed || reason == WEBKIT_NAVIGATION_LINK_CLICKED ||
                reason == WEBKIT_NAVIGATION_FORM_SUBMITTED ||
                reason == WEBKIT_NAVIGATION_BACK_FORWARD ||
                reason == WEBKIT_NAVIGATION_FORM_RESUBMITTED)
                clear_refresh_retry(app);
        }
        api.webkit_web_policy_decision_use(decision);
    } else {
        count_blocked_resource(app, uri, false);
        api.webkit_web_policy_decision_ignore(decision);
    }
    return 1;
}

static Bool on_new_window(Widget *view, void *frame, void *request,
                          void *action, void *decision, void *data)
{
    App *app = data;
    const char *uri = api.webkit_network_request_get_uri(request);
    /* WebKit's LINK_CLICKED reason is 0. No script-opened native windows. */
    char *copy = main_frame(app, frame) && action &&
                 api.webkit_web_navigation_action_get_reason(action) == WEBKIT_NAVIGATION_LINK_CLICKED &&
                 is_https(uri) ? strdup(uri) : NULL;
    api.webkit_web_policy_decision_ignore(decision);
    if (copy) {
        clear_refresh_retry(app);
        api.webkit_web_view_load_uri(view, copy);
        free(copy);
    }
    return 1;
}

static Widget *on_create_window(Widget *view, void *frame, void *data)
{
    (void)view;
    (void)frame;
    (void)data;
    return NULL;
}

static void on_resource(Widget *view, void *frame, void *resource,
                        void *request, void *redirect, void *data)
{
    (void)view;
    (void)frame;
    (void)resource;
    const char *uri = api.webkit_network_request_get_uri(request);
    if (!is_safe_subresource(uri) || (redirect && !is_https(uri))) {
        count_blocked_resource(data, uri, redirect != NULL);
        api.webkit_network_request_set_uri(request, "about:blank");
    }
}

static bool main_document_https(App *app)
{
    return is_https(api.webkit_web_view_get_uri(app->view)) &&
           is_https(api.webkit_web_frame_get_uri(
               api.webkit_web_view_get_main_frame(app->view)));
}

/* A usable main document can be ready before all subresources finish.
 * Some first-party scripts maintain long-lived requests, so the watchdog
 * must stop as soon as the actual HTTPS document is available. */
static void accept_ready_document(App *app, bool finished)
{
    static const char ready_script[] =
        "(function(){return !!document.body&&(document.readyState==='interactive'||"
        "document.readyState==='complete');})();";
    if (!app->request_started || !app->committed || app->error_visible ||
        app->load_failed || !main_document_https(app)) return;
    if (!app->loaded && !finished &&
        api.webkit_web_view_get_load_status(app->view) !=
        WEBKIT_LOAD_FIRST_VISUALLY_NON_EMPTY_LAYOUT &&
        !evaluate_main_boolean(app, ready_script)) return;

    if (!app->loaded) {
        app->loaded = true;
        app->load_deadline = 0;
        clear_refresh_retry(app);
        log_event(app, "load main-document-ready");
    }
    if (!app->adapter_injected && official_document(app)) {
        app->adapter_injected = true;
        app->original_layout = true;
        api.webkit_web_view_execute_script(app->view, app->adapter_source);
        poll_reader(app);
        set_actions(app);
    }
}

static void on_load_start(Widget *view, void *frame, void *data)
{
    (void)view;
    App *app = data;
    if (!main_frame(app, frame) || !app->request_started || app->error_visible) return;
    begin_resource_cycle(app);
    reset_document_for_load(app);
    if (!app->load_deadline)
        app->load_deadline = api.g_get_monotonic_time() + LOAD_TIMEOUT_US;
}

static void on_load_commit(Widget *view, void *frame, void *data)
{
    (void)view;
    App *app = data;
    if (!main_frame(app, frame) || !app->request_started || app->error_visible) return;
    app->committed = true;
    set_refresh_action(app);
    log_event(app, "load main-document-committed");
    accept_ready_document(app, false);
}

static bool is_cancelled_load(const GError *error)
{
    return error &&
        ((error->domain == api.webkit_network_error_quark() &&
          error->code == WEBKIT_NETWORK_ERROR_CANCELLED) ||
         (error->domain == api.webkit_policy_error_quark() &&
          error->code == WEBKIT_POLICY_ERROR_FRAME_LOAD_INTERRUPTED_BY_POLICY_CHANGE));
}

static Bool on_load_error(Widget *view, void *frame, const char *uri, GError *error, void *data)
{
    (void)view;
    (void)uri;
    App *app = data;
    if (!main_frame(app, frame) || !app->request_started) return 0;
    if (app->error_visible || is_cancelled_load(error)) return 1;
    flush_resource_diagnostics(app, true);
    show_load_error(app, "load main-document-error");
    return 1;
}

static void on_load_finish(Widget *view, void *frame, void *data)
{
    (void)view;
    App *app = data;
    if (!main_frame(app, frame) || !app->request_started || app->error_visible) return;
    /* WebKit may finish an interrupted provisional load after a Retry.
     * Only an actual main-frame commit can make the new attempt ready. */
    if (!app->committed) return;
    flush_resource_diagnostics(app, true);
    if (app->load_failed || !main_document_https(app)) {
        show_load_error(app, "load main-document-unavailable");
        return;
    }
    accept_ready_document(app, true);
}

static char *app_path(const char *app_dir, const char *suffix)
{
    size_t length = strlen(app_dir) + strlen(suffix) + 1;
    char *path = malloc(length);
    if (path) snprintf(path, length, "%s%s", app_dir, suffix);
    return path;
}

static char *read_adapter(const char *app_dir)
{
    const char suffix[] = "/waf/reader-adapter.js";
    const char prefix[] = "(function(){" OFFICIAL_JS_GUARD "\n";
    const char *finish =
        "\nif(window.__wereadVoyageReader&&window.__wereadVoyageReader.dispose)"
        "window.__wereadVoyageReader.dispose();"
        "if(window.WereadReader&&window.WereadReader.create)"
        "window.__wereadVoyageReader=window.WereadReader.create(document,{originalLayout:true});"
        "if(window.__wereadVoyageReader)window.__wereadVoyageReader.refresh();})();";
    size_t finish_size = strlen(finish) + 1;
    char *path = app_path(app_dir, suffix);
    if (!path) return NULL;
    FILE *file = fopen(path, "rb");
    free(path);
    if (!file) return NULL;
    char *source = malloc(MAX_SCRIPT_BYTES + sizeof(prefix) + finish_size);
    if (!source) {
        fclose(file);
        return NULL;
    }
    memcpy(source, prefix, sizeof(prefix) - 1);
    size_t size = fread(source + sizeof(prefix) - 1, 1, MAX_SCRIPT_BYTES, file);
    bool good = size > 0 && size < MAX_SCRIPT_BYTES && feof(file) && !ferror(file);
    fclose(file);
    if (!good) {
        free(source);
        return NULL;
    }
    memcpy(source + sizeof(prefix) - 1 + size, finish, finish_size);
    return source;
}

static bool publish_ready(const char *path)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    if (fd < 0) return false;
    if (close(fd) != 0) {
        unlink(path);
        return false;
    }
    return true;
}

static Bool on_map(Widget *widget, Event *event, void *data)
{
    (void)widget;
    (void)event;
    App *app = data;
    if (!app->ready) {
        app->ready = publish_ready(app->options.ready_file);
        if (!app->ready) {
            fprintf(stderr, "weread-host: failed to mark window ready\n");
            app->failed = true;
            quit_requested = 1;
        }
    }
    return 0;
}

static Bool on_delete(Widget *widget, Event *event, void *data)
{
    (void)widget;
    (void)event;
    App *app = data;
    if (app->running) api.gtk_main_quit();
    return 1;
}

static Bool poll_signals(void *data)
{
    App *app = data;
    if (quit_requested) {
        api.gtk_main_quit();
        return 0;
    }
    flush_resource_diagnostics(app, false);
    if (app->load_deadline && app->committed)
        accept_ready_document(app, false);
    if (app->load_deadline && api.g_get_monotonic_time() >= app->load_deadline)
        show_load_error(app, "load main-document-timeout");
    if (power_changed) {
        power_changed = 0;
        if (!awake_for_mapping(app)) {
            clear_hotspot_touch(app);
            app->hotspot_wanted = false;
            apply_native_entry(app);
            set_whisper_touch(app, false);
            suspend_fsr(app);
            memset(app->keys, 0, sizeof(app->keys));
            hide_menu(app);
        } else {
            poll_reader(app);
        }
    }
    if (focus_requested) {
        focus_requested = 0;
        api.gtk_window_present(app->window);
        api.gtk_widget_grab_focus(app->error_visible ? app->error_retry : app->view);
    }
    poll_quick_settings(app);
    poll_brightness(app);
    return 1;
}

static bool validate_webkit_signals(void)
{
    const char *const names[] = {
        "navigation-policy-decision-requested",
        "new-window-policy-decision-requested",
        "create-web-view",
        "resource-request-starting",
        "load-started",
        "load-committed",
        "load-error",
        "load-finished"
    };
    Type view_type = api.webkit_web_view_get_type();
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        if (!api.g_signal_lookup(names[i], view_type)) {
            fprintf(stderr, "weread-host: required WebKit signal unavailable: %s\n", names[i]);
            return false;
        }
    }
    return true;
}

static void size_reader_layout(App *app, int width, int height)
{
    if (width <= 0 || height <= 0 ||
        (app->viewport_width == width && app->viewport_height == height)) return;
    app->viewport_width = width;
    app->viewport_height = height;
    int handle_width = ui_px(width, HANDLE_WIDTH, 48);
    if (handle_width > width) handle_width = width;
    int handle_height = ui_px(width, HANDLE_HEIGHT, 48);
    api.gtk_layout_set_size(app->layout, (UInt)width, (UInt)height);
    api.gtk_widget_set_size_request(app->reader_area, width, height);
    api.gtk_widget_set_size_request(app->hotspot, width, height / 5);
    layout_main_menu(app);
    size_brightness_layout(app, width);
    if (app->menu_body) {
        int handle_font = ui_px(width, 30, 16);
        style_button(app->menu_handle, handle_font, false, 0, 255, ui_px(width, 2, 1));
        set_button_border_edges(app->menu_handle, UI_BORDER_LEFT | UI_BORDER_BOTTOM);
        Requisition handle_text = ui_measure_text(api.gtk_bin_get_child(app->menu_handle), "菜单", 0);
        handle_width = menu_max(handle_width, handle_text.width + 2 * (handle_font / 3));
        if (handle_width > width) handle_width = width;
        handle_height = menu_max(handle_height, handle_text.height + 2 * ui_px(width, 16, 8));
    }
    api.gtk_widget_set_size_request(app->handle_box, handle_width, handle_height);
    api.gtk_layout_move(app->layout, app->handle_box, width - handle_width, 0);
    char message[96];
    snprintf(message, sizeof(message), "menu handle x=%d y=0 width=%d height=%d", width - handle_width,
             handle_width, handle_height);
    log_event(app, message);
}

static void on_layout_size(Widget *widget, Allocation *allocation, void *data)
{
    (void)widget;
    size_reader_layout(data, allocation->width, allocation->height);
}

static bool build_window(App *app)
{
    void *screen = api.gdk_screen_get_default();
    int width = api.gdk_screen_get_width(screen);
    int height = api.gdk_screen_get_height(screen);

    app->window = api.gtk_window_new(GTK_WINDOW_TOPLEVEL);
    app->content_box = api.gtk_vbox_new(0, 0);
    app->layout = api.gtk_layout_new(NULL, NULL);
    app->error_panel = api.gtk_event_box_new();
    app->menu = api.gtk_event_box_new();
    app->menu_body = api.gtk_fixed_new();
    app->menu_refresh = api.gtk_button_new_with_label("刷新本页");
    app->handle_box = api.gtk_event_box_new();
    app->menu_handle = api.gtk_button_new_with_label("菜单");
    app->hotspot = api.gtk_event_box_new();
    app->reader_area = api.gtk_event_box_new();
    if (!app->window || !app->content_box || !app->layout || !app->error_panel ||
        !app->menu || !app->menu_body || !app->menu_refresh ||
        !app->handle_box || !app->menu_handle || !app->hotspot ||
        !app->reader_area) return false;

    api.gtk_window_set_title(app->window, APP_TITLE_WT_OFF);
    api.gtk_window_set_decorated(app->window, 0);
    api.gtk_window_set_default_size(app->window, width, height);
    api.gtk_window_fullscreen(app->window);
    api.gtk_container_add(app->window, app->content_box);
    api.gtk_box_pack_start(app->content_box, app->layout, 1, 1, 0);

    api.gtk_event_box_set_visible_window(app->reader_area, 0);
    api.gtk_event_box_set_above_child(app->reader_area, 0);
    api.gtk_widget_add_events(app->reader_area, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK);
    api.gtk_container_add(app->reader_area, app->view);
    api.gtk_layout_put(app->layout, app->reader_area, 0, 0);
    CONNECT(app->reader_area, "button-press-event", on_reader_area_press, app);
    CONNECT(app->reader_area, "button-release-event", on_reader_area_release, app);

    api.gtk_event_box_set_visible_window(app->hotspot, 0);
    api.gtk_event_box_set_above_child(app->hotspot, 1);
    api.gtk_widget_add_events(app->hotspot, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK |
                              GDK_POINTER_MOTION_MASK);
    api.gtk_layout_put(app->layout, app->hotspot, 0, 0);
    CONNECT(app->hotspot, "button-press-event", on_hotspot_press, app);
    CONNECT(app->hotspot, "button-release-event", on_hotspot_release, app);
    CONNECT(app->hotspot, "motion-notify-event", on_hotspot_motion, app);
    CONNECT(app->hotspot, "grab-broken-event", on_hotspot_grab_broken, app);

    api.gtk_event_box_set_visible_window(app->menu, 1);
    style_surface(app->menu, 255);
    api.gtk_container_add(app->menu, app->menu_body);
    api.gtk_layout_put(app->layout, app->menu, 0, 0);
    api.gtk_widget_add_events(app->menu, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK);
    CONNECT(app->menu, "button-press-event", on_menu_panel_pointer, app);
    CONNECT(app->menu, "button-release-event", on_menu_panel_pointer, app);

    const char *const labels[] = {"收起", "书架", "目录", "隐藏底栏", "亮度", "退出阅读"};
    for (size_t i = 0; i < sizeof(labels) / sizeof(labels[0]); ++i) {
        Widget *button = api.gtk_button_new_with_label(labels[i]);
        if (!button) return false;
        api.gtk_fixed_put(app->menu_body, button, 0, 0);
        if (i == 0) app->menu_close = button;
        else if (i == 4) app->menu_brightness = button;
        else if (i == 5) app->menu_exit = button;
        else app->actions[i - 1] = button;
        CONNECT(button, "button-press-event", on_menu_press, app);
        CONNECT(button, "clicked", on_menu_action, app);
    }

    api.gtk_fixed_put(app->menu_body, app->menu_refresh, 0, 0);
    CONNECT(app->menu_refresh, "button-press-event", on_menu_press, app);
    CONNECT(app->menu_refresh, "clicked", on_menu_action, app);

    app->battery_label = api.gtk_label_new("电量 —");
    app->battery_icon = api.gtk_drawing_area_new();
    app->battery_percent = -1;
    if (!app->battery_label || !app->battery_icon) return false;
    api.gtk_misc_set_alignment(app->battery_label, 1.0f, 0.5f);
    api.gtk_fixed_put(app->menu_body, app->battery_label, 0, 0);
    api.gtk_fixed_put(app->menu_body, app->battery_icon, 0, 0);
    CONNECT(app->battery_icon, "expose-event", on_battery_expose, app);
    for (size_t i = 0; i < sizeof(app->menu_lines) / sizeof(app->menu_lines[0]); ++i) {
        app->menu_lines[i] = ui_line(0);
        if (!app->menu_lines[i]) return false;
        api.gtk_fixed_put(app->menu_body, app->menu_lines[i], 0, 0);
    }

    if (!build_brightness_panel(app)) return false;

    api.gtk_event_box_set_visible_window(app->handle_box, 1);
    style_surface(app->handle_box, 255);
    api.gtk_container_add(app->handle_box, app->menu_handle);
    api.gtk_layout_put(app->layout, app->handle_box, 0, 0);
    CONNECT(app->menu_handle, "button-press-event", on_menu_press, app);
    CONNECT(app->menu_handle, "clicked", on_menu_handle, app);
    size_reader_layout(app, width, height);
    CONNECT(app->layout, "size-allocate", on_layout_size, app);

    if (!build_error_panel(app, width, height)) return false;

    CONNECT(app->view, "navigation-policy-decision-requested", on_navigation, app);
    CONNECT(app->view, "new-window-policy-decision-requested", on_new_window, app);
    CONNECT(app->view, "create-web-view", on_create_window, app);
    CONNECT(app->view, "resource-request-starting", on_resource, app);
    CONNECT(app->view, "load-started", on_load_start, app);
    CONNECT(app->view, "load-committed", on_load_commit, app);
    CONNECT(app->view, "load-error", on_load_error, app);
    CONNECT(app->view, "load-finished", on_load_finish, app);
    CONNECT(app->window, "map-event", on_map, app);
    CONNECT(app->window, "delete-event", on_delete, app);
    CONNECT(app->window, "focus-in-event", on_focus_in, app);
    CONNECT(app->window, "focus-out-event", on_focus_out, app);
    CONNECT(app->window, "key-press-event", on_key_press, app);
    CONNECT(app->window, "key-release-event", on_key_release, app);
    return true;
}

static bool parse_options(int argc, char **argv, Options *options)
{
    if (argc == 2 && !strcmp(argv[1], "--probe")) {
        options->probe = true;
        return true;
    }
    if (argc < 2 || strcmp(argv[1], "--run")) return false;
    for (int i = 2; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--app-dir") && !options->app_dir) {
            options->app_dir = argv[i + 1];
        } else if (!strcmp(argv[i], "--cookie-file") && !options->cookie_file) {
            options->cookie_file = argv[i + 1];
        } else if (!strcmp(argv[i], "--ready-file") && !options->ready_file) {
            options->ready_file = argv[i + 1];
        } else if (!strcmp(argv[i], "--awake-file") && !options->awake_file) {
            options->awake_file = argv[i + 1];
        } else if (!strcmp(argv[i], "--pagepress-preference-file") && !options->preference_file) {
            options->preference_file = argv[i + 1];
        } else if (!strcmp(argv[i], "--mode") && options->mode == RUN_MODE_UNSPECIFIED) {
            if (!strcmp(argv[i + 1], "normal")) options->mode = RUN_MODE_NORMAL;
            else if (!strcmp(argv[i + 1], "no-framework")) options->mode = RUN_MODE_NO_FRAMEWORK;
            else return false;
        } else if (!strcmp(argv[i], "--quick-settings-helper") && !options->quick_settings_helper) {
            options->quick_settings_helper = argv[i + 1];
        } else if (!strcmp(argv[i], "--input")) {
            if (!strcmp(argv[i + 1], "adapter")) options->mapped_input = true;
            else if (!strcmp(argv[i + 1], "system")) options->mapped_input = false;
            else return false;
        } else {
            return false;
        }
    }
    return argc % 2 == 0 && options->app_dir && options->app_dir[0] == '/' &&
           options->cookie_file && options->cookie_file[0] == '/' &&
           options->ready_file && options->ready_file[0] == '/' &&
           (!options->awake_file || options->awake_file[0] == '/') &&
           (!options->preference_file || options->preference_file[0] == '/') &&
           (!options->quick_settings_helper || options->quick_settings_helper[0] == '/');
}

/* The supervisor can still report the last stage when a firmware library
 * terminates the host before its GTK window appears. Store fixed labels
 * only, in the same private session directory as the ready marker. */
static void record_startup_stage(const char *path, const char *stage)
{
    if (!path) return;
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_NONBLOCK, 0600);
    if (fd >= 0) {
        (void)write(fd, stage, strlen(stage));
        close(fd);
    }
}

int main(int argc, char **argv)
{
    App app = {0};
    if (!parse_options(argc, argv, &app.options)) {
        fprintf(stderr, "usage: weread-host --probe\n"
                "       weread-host --run --app-dir DIR --cookie-file FILE "
                "--ready-file FILE [--awake-file FILE] [--pagepress-preference-file FILE] "
                "[--input system|adapter] [--mode normal|no-framework] "
                "[--quick-settings-helper FILE]\n");
        return 2;
    }
    umask(0077);
    if (!app.options.probe) {
        struct sigaction action = {0};
        action.sa_handler = on_signal;
        sigemptyset(&action.sa_mask);
        sigaction(SIGTERM, &action, NULL);
        sigaction(SIGINT, &action, NULL);
        sigaction(SIGUSR1, &action, NULL);
        sigaction(SIGUSR2, &action, NULL);
    }
    char *stage_path = app.options.probe ? NULL : app_path(app.options.ready_file, ".stage");
    record_startup_stage(stage_path, "libraries\n");
    if (!load_system_libraries()) return 1;
    if (!api.gtk_init_check(NULL, NULL)) {
        fprintf(stderr, "weread-host: GTK display unavailable\n");
        return 1;
    }
    void *screen = api.gdk_screen_get_default();
    if (!screen || api.gdk_screen_get_width(screen) <= 0 ||
        api.gdk_screen_get_height(screen) <= 0) return 1;

    record_startup_stage(stage_path, "webkit\n");
    app.view = api.webkit_web_view_new();
    if (!app.view || !validate_webkit_signals()) return 1;
    configure_view(app.view);
    Object *session = api.webkit_get_default_session();
    if (!session || !configure_session(session) || !load_stock_revocation_support()) {
        fprintf(stderr, "weread-host: system TLS validation unavailable\n");
        return EXIT_TLS_UNAVAILABLE;
    }
    if (app.options.probe) {
        api.gtk_widget_destroy(app.view);
        return 0;
    }
    record_startup_stage(stage_path, "certman\n");
    if (!start_stock_revocation(session, app.options.cookie_file)) {
        fprintf(stderr, "weread-host: system certificate validation unavailable\n");
        return EXIT_TLS_UNAVAILABLE;
    }
    record_startup_stage(stage_path, "cookies\n");
    if (!install_cookie_jar(session, app.options.cookie_file)) return 1;
    app.diagnostics_marker = app_path(app.options.app_dir, "/diagnostics.enable");
    app.diagnostics_log = app_path(app.options.app_dir, "/diagnostics.log");
    if (app.options.preference_file) {
        app.preference_request = app_path(app.options.preference_file, ".request");
        if (!app.preference_request) return 1;
    }
    app.original_layout = true;
    record_startup_stage(stage_path, "reader-adapter\n");
    app.adapter_source = read_adapter(app.options.app_dir);
    if (!app.adapter_source) {
        fprintf(stderr, "weread-host: reader adapter unavailable\n");
        return 1;
    }
    record_startup_stage(stage_path, "window\n");
    if (!build_window(&app)) return 1;
    configure_resource_diagnostics(&app, session);
    log_event(&app, "menu native-hotspot top=20percent");
    log_event(&app, "input wm-whisper-touch=disabled");
    record_startup_stage(stage_path, "pagepress\n");
    if (app.options.mapped_input) {
        app.fsr = fsr_input_new(on_fsr_turn, &app);
        if (app.fsr) fsr_input_set_logger(app.fsr, on_fsr_log);
        else log_event(&app, "input evdev initialization unavailable");
    }

    record_startup_stage(stage_path, "map-window\n");
    app.running = true;
    api.g_timeout_add(150, poll_signals, &app);
    api.g_timeout_add(500, poll_reader, &app);
    api.gtk_widget_show_all(app.reader_area);
    api.gtk_widget_show(app.layout);
    api.gtk_widget_show(app.content_box);
    api.gtk_widget_show(app.window);
    api.gtk_window_present(app.window);
    record_startup_stage(stage_path, "site-load\n");
    start_site_load(&app);
    free(stage_path);
    api.gtk_main();

    stop_resource_diagnostics(&app);
    app.running = false;
    clear_hotspot_touch(&app);
    set_whisper_touch(&app, false);
    fsr_input_free(app.fsr);
    app.fsr = NULL;
    cancel_quick_settings(&app);
    frontlight_async_free(app.frontlight);
    app.frontlight = NULL;
    api.gtk_widget_destroy(app.window);
    api.soup_session_abort(session);
    cleanup_stock_revocation();
    if (app.ready) unlink(app.options.ready_file);
    free(app.adapter_source);
    free(app.diagnostics_marker);
    free(app.diagnostics_log);
    free(app.preference_request);
    clear_refresh_retry(&app);
    if (app.compat_requested) return EXIT_COMPAT_WINDOW;
    return app.failed ? 1 : 0;
}
