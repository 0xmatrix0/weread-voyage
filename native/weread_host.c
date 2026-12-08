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
#define MENU_HEIGHT 64
#define REFRESH_HEIGHT 64
#define BATTERY_BADGE_PAD_X 8
#define BATTERY_BADGE_PAD_Y 4
#define BRIGHTNESS_HEADER_HEIGHT 64
#define BRIGHTNESS_TRACK_HEIGHT 80
#define BRIGHTNESS_STEP_HEIGHT 72
#define BRIGHTNESS_PANEL_HEIGHT (BRIGHTNESS_HEADER_HEIGHT + BRIGHTNESS_TRACK_HEIGHT + BRIGHTNESS_STEP_HEIGHT)
#define HANDLE_WIDTH 132
#define HANDLE_HEIGHT 56
#define HOTSPOT_HOLD_MS 450
#define HOTSPOT_DRAG_PIXELS 18
#define ERROR_BUTTON_HEIGHT 76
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
    uint32_t pixel;
    uint16_t red, green, blue;
} GdkColor;

enum {
    GTK_WINDOW_TOPLEVEL = 0,
    GTK_RELIEF_NONE = 2,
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
    F(Widget *, gtk_hbox_new, (Bool, int)) \
    F(Widget *, gtk_vbox_new, (Bool, int)) \
    F(Widget *, gtk_label_new, (const char *)) \
    F(void, gtk_label_set_line_wrap, (Widget *, Bool)) \
    F(void, gtk_label_set_markup, (Widget *, const char *)) \
    F(void, gtk_misc_set_padding, (Widget *, int, int)) \
    F(void, gtk_box_pack_start, (Widget *, Widget *, Bool, Bool, UInt)) \
    F(Widget *, gtk_button_new_with_label, (const char *)) \
    F(void, gtk_button_set_label, (Widget *, const char *)) \
    F(void, gtk_widget_get_allocation, (Widget *, Allocation *)) \
    F(void, gtk_widget_size_request, (Widget *, Requisition *)) \
    F(Widget *, gtk_drawing_area_new, (void)) \
    F(void, gtk_widget_queue_draw, (Widget *)) \
    F(void *, gdk_gc_new, (void *)) \
    F(void, gdk_gc_set_rgb_fg_color, (void *, const GdkColor *)) \
    F(void, gdk_draw_rectangle, (void *, void *, Bool, int, int, int, int)) \
    F(void, gtk_button_set_relief, (Widget *, int)) \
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
    Options options;
    Widget *window;
    Widget *view;
    Widget *content_box;
    Widget *layout;
    Widget *error_panel;
    Widget *error_retry;
    Widget *error_compat;
    Widget *menu;
    Widget *menu_refresh;
    Widget *menu_refresh_box;
    Widget *battery_badge;
    Widget *battery_label;
    Widget *brightness_panel;
    Widget *menu_brightness;
    Widget *brightness_back;
    Widget *brightness_minus;
    Widget *brightness_plus;
    Widget *brightness_exit;
    Widget *brightness_label;
    Widget *brightness_track;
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
    int menu_extras_y;
    Allocation battery_badge_bounds;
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
    if (app->actions[2])
        api.gtk_button_set_label(app->actions[2], app->original_layout ? "隐藏底栏" : "恢复底栏");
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
    char markup[96];
    if (battery_read_percent(&percent) && percent >= 0 && percent <= 100) {
        snprintf(markup, sizeof(markup),
                 "<span size='large' weight='bold'>电量 %d%%</span>", percent);
        char message[48];
        snprintf(message, sizeof(message), "battery percent=%d", percent);
        log_event(app, message);
    } else {
        snprintf(markup, sizeof(markup), "<b>电量未知</b>");
        log_event(app, "battery unavailable");
    }
    api.gtk_label_set_markup(app->battery_label, markup);
}

static void position_battery_badge(App *app, int menu_height, int width, int height)
{
    if (!app->battery_badge || !app->menu_open || app->brightness_open ||
        menu_height <= 0 || width <= 0 || height <= 0) return;
    int x = app->viewport_width > width ? app->viewport_width - width : 0;
    Allocation previous = app->battery_badge_bounds;
    if (previous.x == x && previous.y == menu_height &&
        previous.width == width && previous.height == height) return;
    app->battery_badge_bounds = (Allocation){x, menu_height, width, height};
    if (previous.x != x || previous.y != menu_height)
        api.gtk_layout_move(app->layout, app->battery_badge, x, menu_height);
    char message[96];
    snprintf(message, sizeof(message), "battery badge x=%d y=%d width=%d height=%d",
             x, menu_height, width, height);
    log_event(app, message);
}

static void position_menu_extras(App *app, int menu_height)
{
    if (!app->menu_open || app->brightness_open || menu_height <= 0) return;
    if (app->menu_extras_y != menu_height) {
        app->menu_extras_y = menu_height;
        if (app->menu_refresh_box)
            api.gtk_layout_move(app->layout, app->menu_refresh_box, 0, menu_height);
    }
    position_battery_badge(app, menu_height, app->battery_badge_bounds.width,
                           app->battery_badge_bounds.height);
}

static void on_menu_size(Widget *widget, Allocation *allocation, void *data)
{
    (void)widget;
    position_menu_extras(data, allocation->height);
}

static void on_battery_badge_size(Widget *widget, Allocation *allocation, void *data)
{
    (void)widget;
    App *app = data;
    position_battery_badge(app, app->menu_extras_y, allocation->width,
                           allocation->height);
}

/* The refresh button and battery status occupy opposite sides beneath the
 * native button row, with the reader exposed between them. */
static void show_main_menu_widgets(App *app)
{
    api.gtk_widget_show_all(app->menu);
    raise_widget_window(app->menu);
    Requisition menu = {0};
    api.gtk_widget_size_request(app->menu, &menu);
    position_menu_extras(app, menu.height > 0 ? menu.height : MENU_HEIGHT);
    if (app->menu_refresh_box) {
        api.gtk_widget_show_all(app->menu_refresh_box);
        raise_widget_window(app->menu_refresh_box);
    }
    if (app->battery_badge) {
        refresh_battery_badge(app);
        api.gtk_widget_show_all(app->battery_badge);
        Requisition badge = {0};
        api.gtk_widget_size_request(app->battery_badge, &badge);
        position_battery_badge(app, app->menu_extras_y, badge.width, badge.height);
        raise_widget_window(app->battery_badge);
    }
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
    if (app->menu_refresh_box) api.gtk_widget_hide(app->menu_refresh_box);
    if (app->battery_badge) api.gtk_widget_hide(app->battery_badge);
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
    int x, y, width, height;
} BrightnessTrack;

static bool valid_brightness_level(int level)
{
    return level >= FRONTLIGHT_MIN_LEVEL && level <= FRONTLIGHT_MAX_LEVEL;
}

static BrightnessTrack brightness_track_geometry(int width, int height)
{
    int margin = width >= 96 ? 32 : width / 8;
    int track_height = height >= 40 ? 28 : height / 2;
    BrightnessTrack track = {margin, (height - track_height) / 2,
                             width - 2 * margin, track_height};
    return track;
}

static int brightness_position(double x, int width)
{
    BrightnessTrack track = brightness_track_geometry(width, BRIGHTNESS_TRACK_HEIGHT);
    int range = FRONTLIGHT_MAX_LEVEL - FRONTLIGHT_MIN_LEVEL;
    if (track.width < 2 || x != x) return -1;
    if (x <= track.x) return FRONTLIGHT_MIN_LEVEL;
    if (x >= track.x + track.width - 1) return FRONTLIGHT_MAX_LEVEL;
    return FRONTLIGHT_MIN_LEVEL + (int)((x - track.x) * range / (track.width - 1) + 0.5);
}

static void brightness_rectangle(void *window, void *gc, bool black,
                                 int x, int y, int width, int height)
{
    if (width <= 0 || height <= 0) return;
    uint16_t value = black ? 0 : 65535;
    GdkColor color = {0, value, value, value};
    api.gdk_gc_set_rgb_fg_color(gc, &color);
    api.gdk_draw_rectangle(window, gc, 1, x, y, width, height);
}

/* Do not rely on the Kindle GTK theme's scale/trough artwork. The drawing
 * area uses explicit black and white geometry, including the selected fill,
 * a striped marker and five major tick marks. */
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
    BrightnessTrack track = brightness_track_geometry(allocation.width, allocation.height);
    brightness_rectangle(window, gc, false, 0, 0, allocation.width, allocation.height);
    brightness_rectangle(window, gc, true, track.x, track.y, track.width, track.height);
    brightness_rectangle(window, gc, false, track.x + 3, track.y + 3,
                         track.width - 6, track.height - 6);
    int range = FRONTLIGHT_MAX_LEVEL - FRONTLIGHT_MIN_LEVEL;
    for (int level = FRONTLIGHT_MIN_LEVEL; level <= FRONTLIGHT_MAX_LEVEL; level += 6) {
        int offset = ((track.width - 1) * (level - FRONTLIGHT_MIN_LEVEL) + range / 2) / range;
        brightness_rectangle(window, gc, true, track.x + offset - 1,
                             track.y + track.height + 5, 3, 7);
    }
    if (valid_brightness_level(app->brightness_display)) {
        int level = app->brightness_display - FRONTLIGHT_MIN_LEVEL;
        int fill = ((track.width - 6) * level + range / 2) / range;
        int marker = track.x + ((track.width - 1) * level + range / 2) / range;
        brightness_rectangle(window, gc, true, track.x + 3, track.y + 3,
                             fill, track.height - 6);
        brightness_rectangle(window, gc, true, marker - 5, track.y - 8,
                             11, track.height + 16);
        brightness_rectangle(window, gc, false, marker - 1, track.y - 5,
                             3, track.height + 10);
    }
    api.g_object_unref(gc);
    return 1;
}

static void render_brightness(App *app)
{
    int level = -1;
    const char *label = "亮度不可用";
    if (app->brightness_dragging) {
        level = app->brightness_preview;
        label = "预览";
    } else if (app->brightness_pending) {
        level = app->brightness_target;
        label = valid_brightness_level(level) ? "目标" : "读取中";
    } else if (app->brightness_known) {
        level = app->brightness_level;
        label = app->brightness_failed ? "未达目标" : "亮度";
    }
    app->brightness_display = level;
    char markup[128];
    if (valid_brightness_level(level))
        snprintf(markup, sizeof(markup), "%s <span size='x-large' weight='bold'>%d/%d</span>",
                 label, level, FRONTLIGHT_MAX_LEVEL);
    else
        snprintf(markup, sizeof(markup), "<span size='large' weight='bold'>%s</span>", label);
    api.gtk_label_set_markup(app->brightness_label, markup);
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
    if (!app->frontlight) app->frontlight = frontlight_async_new();
    app->brightness_latest_token = next_brightness_token(app);
    app->brightness_request_kind = BRIGHTNESS_READ;
    app->brightness_pending = app->frontlight &&
        frontlight_async_read(app->frontlight, app->brightness_latest_token);
    render_brightness(app);
    api.gtk_widget_hide(app->menu);
    if (app->menu_refresh_box) api.gtk_widget_hide(app->menu_refresh_box);
    if (app->battery_badge) api.gtk_widget_hide(app->battery_badge);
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
    return brightness_position(x, allocation.width);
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

#define CONNECT(object, signal, callback, data) \
    api.g_signal_connect_data((object), (signal), (Callback)(callback), (data), NULL, 0)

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
    int handle_width = width < HANDLE_WIDTH ? width : HANDLE_WIDTH;
    api.gtk_layout_set_size(app->layout, (UInt)width, (UInt)height);
    api.gtk_widget_set_size_request(app->reader_area, width, height);
    api.gtk_widget_set_size_request(app->hotspot, width, height / 5);
    api.gtk_widget_set_size_request(app->menu, width, MENU_HEIGHT);
    if (app->menu_refresh_box)
        api.gtk_widget_set_size_request(app->menu_refresh_box, width / 3, REFRESH_HEIGHT);
    position_menu_extras(app, app->menu_extras_y);
    if (app->brightness_panel) {
        int side_width = width / 5;
        api.gtk_widget_set_size_request(app->brightness_panel, width, BRIGHTNESS_PANEL_HEIGHT);
        api.gtk_widget_set_size_request(app->brightness_back, side_width, BRIGHTNESS_HEADER_HEIGHT);
        api.gtk_widget_set_size_request(app->brightness_exit, side_width, BRIGHTNESS_HEADER_HEIGHT);
    }
    api.gtk_widget_set_size_request(app->handle_box, handle_width, HANDLE_HEIGHT);
    api.gtk_layout_move(app->layout, app->handle_box, width - handle_width, 0);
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
    app->error_panel = api.gtk_vbox_new(0, 12);
    app->menu = api.gtk_event_box_new();
    app->menu_refresh = api.gtk_button_new_with_label("刷新本页");
    app->menu_refresh_box = api.gtk_event_box_new();
    app->handle_box = api.gtk_event_box_new();
    app->menu_handle = api.gtk_button_new_with_label("菜单 / 退出");
    app->hotspot = api.gtk_event_box_new();
    app->reader_area = api.gtk_event_box_new();
    Widget *menu_row = api.gtk_hbox_new(1, 0);
    if (!app->window || !app->content_box || !app->layout || !app->error_panel ||
        !app->menu || !app->menu_refresh || !app->menu_refresh_box ||
        !app->handle_box || !app->menu_handle || !app->hotspot ||
        !app->reader_area || !menu_row) return false;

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
    api.gtk_container_add(app->menu, menu_row);
    api.gtk_layout_put(app->layout, app->menu, 0, 0);
    CONNECT(app->menu, "size-allocate", on_menu_size, app);

    const char *const labels[] = {"收起", "书架", "目录", "隐藏底栏", "亮度", "退出阅读"};
    for (size_t i = 0; i < sizeof(labels) / sizeof(labels[0]); ++i) {
        Widget *button = api.gtk_button_new_with_label(labels[i]);
        if (!button) return false;
        api.gtk_widget_set_size_request(button, -1, MENU_HEIGHT);
        api.gtk_box_pack_start(menu_row, button, 1, 1, 0);
        if (i == 0) app->menu_close = button;
        else if (i == 4) app->menu_brightness = button;
        else if (i == 5) app->menu_exit = button;
        else app->actions[i - 1] = button;
        CONNECT(button, "button-press-event", on_menu_press, app);
        CONNECT(button, "clicked", on_menu_action, app);
    }

    api.gtk_event_box_set_visible_window(app->menu_refresh_box, 1);
    api.gtk_container_add(app->menu_refresh_box, app->menu_refresh);
    api.gtk_layout_put(app->layout, app->menu_refresh_box, 0, MENU_HEIGHT);
    CONNECT(app->menu_refresh, "button-press-event", on_menu_press, app);
    CONNECT(app->menu_refresh, "clicked", on_menu_action, app);

    app->battery_badge = api.gtk_event_box_new();
    app->battery_label = api.gtk_label_new("电量未知");
    if (!app->battery_badge || !app->battery_label) return false;
    api.gtk_event_box_set_visible_window(app->battery_badge, 1);
    api.gtk_misc_set_padding(app->battery_label, BATTERY_BADGE_PAD_X, BATTERY_BADGE_PAD_Y);
    api.gtk_container_add(app->battery_badge, app->battery_label);
    api.gtk_widget_show(app->battery_label);
    api.gtk_widget_add_events(app->battery_badge, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK);
    api.gtk_layout_put(app->layout, app->battery_badge, 0, MENU_HEIGHT);
    CONNECT(app->battery_badge, "size-allocate", on_battery_badge_size, app);
    /* The status chip has no page action. A touch there dismisses the menu
     * just like a touch elsewhere outside the main button row. */
    CONNECT(app->battery_badge, "button-press-event", on_reader_area_press, app);
    CONNECT(app->battery_badge, "button-release-event", on_reader_area_release, app);

    app->brightness_panel = api.gtk_event_box_new();
    Widget *brightness_box = api.gtk_vbox_new(0, 0);
    Widget *brightness_header = api.gtk_hbox_new(0, 0);
    Widget *brightness_steps = api.gtk_hbox_new(1, 0);
    app->brightness_label = api.gtk_label_new("读取中");
    app->brightness_track = api.gtk_drawing_area_new();
    app->brightness_back = api.gtk_button_new_with_label("返回");
    app->brightness_minus = api.gtk_button_new_with_label("−  减一档");
    app->brightness_plus = api.gtk_button_new_with_label("＋  加一档");
    app->brightness_exit = api.gtk_button_new_with_label("退出阅读");
    if (!app->brightness_panel || !brightness_box || !brightness_header ||
        !brightness_steps || !app->brightness_label || !app->brightness_track ||
        !app->brightness_back || !app->brightness_minus || !app->brightness_plus ||
        !app->brightness_exit) return false;
    api.gtk_event_box_set_visible_window(app->brightness_panel, 1);
    api.gtk_container_add(app->brightness_panel, brightness_box);
    api.gtk_layout_put(app->layout, app->brightness_panel, 0, 0);
    api.gtk_widget_set_size_request(brightness_header, -1, BRIGHTNESS_HEADER_HEIGHT);
    api.gtk_widget_set_size_request(app->brightness_track, -1, BRIGHTNESS_TRACK_HEIGHT);
    api.gtk_widget_set_size_request(brightness_steps, -1, BRIGHTNESS_STEP_HEIGHT);
    api.gtk_box_pack_start(brightness_box, brightness_header, 0, 1, 0);
    api.gtk_box_pack_start(brightness_box, app->brightness_track, 1, 1, 0);
    api.gtk_box_pack_start(brightness_box, brightness_steps, 0, 1, 0);
    api.gtk_box_pack_start(brightness_header, app->brightness_back, 0, 1, 0);
    api.gtk_box_pack_start(brightness_header, app->brightness_label, 1, 1, 0);
    api.gtk_box_pack_start(brightness_header, app->brightness_exit, 0, 1, 0);
    api.gtk_box_pack_start(brightness_steps, app->brightness_minus, 1, 1, 0);
    api.gtk_box_pack_start(brightness_steps, app->brightness_plus, 1, 1, 0);
    api.gtk_widget_add_events(app->brightness_track, GDK_BUTTON_PRESS_MASK |
                              GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK);
    Widget *const brightness_buttons[] = {
        app->brightness_back, app->brightness_minus, app->brightness_plus, app->brightness_exit
    };
    for (size_t i = 0; i < sizeof(brightness_buttons) / sizeof(brightness_buttons[0]); ++i) {
        CONNECT(brightness_buttons[i], "button-press-event", on_menu_press, app);
        CONNECT(brightness_buttons[i], "clicked", on_brightness_action, app);
    }
    CONNECT(app->brightness_track, "expose-event", on_brightness_expose, app);
    CONNECT(app->brightness_track, "button-press-event", on_brightness_press, app);
    CONNECT(app->brightness_track, "motion-notify-event", on_brightness_motion, app);
    CONNECT(app->brightness_track, "button-release-event", on_brightness_release, app);
    CONNECT(app->brightness_track, "grab-broken-event", on_brightness_grab_broken, app);

    api.gtk_event_box_set_visible_window(app->handle_box, 1);
    api.gtk_container_add(app->handle_box, app->menu_handle);
    api.gtk_layout_put(app->layout, app->handle_box, 0, 0);
    CONNECT(app->menu_handle, "button-press-event", on_menu_press, app);
    CONNECT(app->menu_handle, "clicked", on_menu_handle, app);
    size_reader_layout(app, width, height);
    CONNECT(app->layout, "size-allocate", on_layout_size, app);

    api.gtk_box_pack_start(app->content_box, app->error_panel, 1, 1, 0);
    api.gtk_container_set_border_width(app->error_panel, 32);
    Widget *error_title = api.gtk_label_new("微信读书加载失败");
    Widget *error_info = api.gtk_label_new("请检查网络后重试，或使用系统兼容窗口。");
    if (!error_title || !error_info) return false;
    api.gtk_label_set_line_wrap(error_title, 1);
    api.gtk_label_set_line_wrap(error_info, 1);
    api.gtk_box_pack_start(app->error_panel, error_title, 0, 0, 16);
    api.gtk_box_pack_start(app->error_panel, error_info, 0, 0, 16);

    const char *const error_labels[] = {"重试", "使用系统兼容窗口", "退出阅读"};
    for (size_t i = 0; i < sizeof(error_labels) / sizeof(error_labels[0]); ++i) {
        Widget *button = api.gtk_button_new_with_label(error_labels[i]);
        if (!button) return false;
        api.gtk_widget_set_size_request(button, -1, ERROR_BUTTON_HEIGHT);
        api.gtk_box_pack_start(app->error_panel, button, 0, 0, 0);
        if (i == 0) app->error_retry = button;
        else if (i == 1) app->error_compat = button;
        CONNECT(button, "clicked", on_error_action, app);
    }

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
