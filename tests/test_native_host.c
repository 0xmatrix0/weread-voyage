/* Host-side tests for the pure policy and local state portions of the GTK host.
 * No GTK or Kindle libraries are needed for these tests. */
#define main host_entry
#include "../native/weread_host.c"
#undef main
#include <assert.h>

FsrInput *fsr_input_new(FsrInputTurn turn, void *context)
{
    (void)turn; (void)context;
    return NULL;
}
int fsr_input_set_active(FsrInput *input, int active)
{
    (void)input; (void)active;
    return 0;
}
int fsr_input_is_active(const FsrInput *input)
{
    (void)input;
    return 0;
}
int fsr_input_block_system_key(FsrInput *input, int direction, int pressed)
{
    (void)input; (void)direction; (void)pressed;
    return 0;
}
void fsr_input_free(FsrInput *input)
{
    (void)input;
}

static int main_frame_value, sub_frame_value;
static int decision_used, decision_ignored, evaluations, loads;
static const char *request_uri, *view_uri, *frame_uri;
static const char *changed_resource;
static const char *executed_script;
static const char *expected_load;
static int navigation_reason;
static bool reading;
static bool document_ready;
static int view_load_status;
static bool menu_availability[3];
static int test_widgets[6];
static bool menu_sensitivity[3];
static Widget *hidden_widget, *shown_widget, *focused_widget;
static int stops, quits;
static int64_t now_us = 100;

static void *get_main_frame(Widget *view)
{
    (void)view;
    return &main_frame_value;
}
static const char *get_request_uri(void *request)
{
    (void)request;
    return request_uri;
}
static const char *get_view_uri(Widget *view)
{
    (void)view;
    return view_uri;
}
static int get_load_status(Widget *view)
{
    (void)view;
    return view_load_status;
}
static const char *get_frame_uri(void *frame)
{
    assert(frame == &main_frame_value);
    return frame_uri;
}
static void decision_use(void *decision)
{
    (void)decision;
    ++decision_used;
}
static void decision_ignore(void *decision)
{
    (void)decision;
    ++decision_ignored;
}
static void execute_script(Widget *view, const char *source)
{
    (void)view;
    ++evaluations;
    executed_script = source;
}
static void set_request_uri(void *request, const char *uri)
{
    (void)request;
    changed_resource = uri;
}
static int get_navigation_reason(void *action)
{
    (void)action;
    return navigation_reason;
}
static void load_uri(Widget *view, const char *uri)
{
    (void)view;
    assert(!strcmp(uri, expected_load));
    ++loads;
}

static void *get_global_context(void *frame)
{
    return frame;
}
static void *js_create(const char *script)
{
    return (void *)script;
}
static void js_release(void *source)
{
    (void)source;
}
static void *js_evaluate(void *context, void *source, void *this_object,
                         void *url, int line, void **exception)
{
    (void)context; (void)this_object; (void)url; (void)line; (void)exception;
    return source;
}
static bool js_is_boolean(void *context, void *value)
{
    (void)context; (void)value;
    return true;
}
static bool js_to_boolean(void *context, void *value)
{
    (void)context;
    const char *script = value;
    if (strstr(script, "document.readyState")) return document_ready;
    if (strstr(script, "canBookshelf")) return menu_availability[0];
    if (strstr(script, "canContents")) return menu_availability[1];
    if (!strstr(script, "canPageTurn")) return menu_availability[2];
    return reading;
}

static void widget_sensitive(Widget *widget, Bool sensitive)
{
    for (size_t i = 0; i < 3; ++i) {
        if (widget == &test_widgets[i]) menu_sensitivity[i] = sensitive;
    }
}
static void widget_hide(Widget *widget)
{
    hidden_widget = widget;
}
static void widget_show_all(Widget *widget)
{
    shown_widget = widget;
}
static void widget_focus(Widget *widget)
{
    focused_widget = widget;
}
static void stop_loading(Widget *view)
{
    (void)view;
    ++stops;
}
static void main_quit(void)
{
    ++quits;
}
static int64_t monotonic_time(void)
{
    return now_us;
}
static UInt network_quark(void)
{
    return 1;
}
static UInt policy_quark(void)
{
    return 2;
}


static void configure_stubs(void)
{
    api.webkit_web_view_get_main_frame = get_main_frame;
    api.webkit_network_request_get_uri = get_request_uri;
    api.webkit_web_view_get_uri = get_view_uri;
    api.webkit_web_view_get_load_status = get_load_status;
    api.webkit_web_frame_get_uri = get_frame_uri;
    api.webkit_web_policy_decision_use = decision_use;
    api.webkit_web_policy_decision_ignore = decision_ignore;
    api.webkit_web_view_execute_script = execute_script;
    api.webkit_network_request_set_uri = set_request_uri;
    api.webkit_web_navigation_action_get_reason = get_navigation_reason;
    api.webkit_web_view_load_uri = load_uri;
    api.webkit_web_frame_get_global_context = get_global_context;
    api.JSStringCreateWithUTF8CString = js_create;
    api.JSStringRelease = js_release;
    api.JSEvaluateScript = js_evaluate;
    api.JSValueIsBoolean = js_is_boolean;
    api.JSValueToBoolean = js_to_boolean;
    api.gtk_widget_set_sensitive = widget_sensitive;
    api.gtk_widget_hide = widget_hide;
    api.gtk_widget_show_all = widget_show_all;
    api.gtk_widget_grab_focus = widget_focus;
    api.webkit_web_view_stop_loading = stop_loading;
    api.gtk_main_quit = main_quit;
    api.g_get_monotonic_time = monotonic_time;
    api.webkit_network_error_quark = network_quark;
    api.webkit_policy_error_quark = policy_quark;
}

static void test_origins(void)
{
    const char *allowed[] = {
        SITE_URL,
        "https://INK.WEREAD.QQ.COM:443/",
        "https://weread.qq.com/wrwebsimplenjlogic/login",
        "https://weread.qq.com:443/book",
        "https://weread.qq.com?state=foo"
    };
    for (size_t i = 0; i < sizeof(allowed) / sizeof(allowed[0]); ++i)
        assert(is_official_origin(allowed[i]));

    const char *rejected[] = {
        NULL, "", "http://ink.weread.qq.com/", "https://ink.weread.qq.com.evil/",
        "https://weread.qq.com.example.com/", "https://other.weread.qq.com/",
        "https://weread.qq.com:444/", "https://ink.weread.qq.com@evil.example/",
        "https://evil.example@weread.qq.com/", "https://weread.qq.com:443@evil.example/",
        "https://weread.qq.com\\@evil.example/", "https://weread.qq.com%00/",
        "https://weread.qq.com./", " https://weread.qq.com/",
        "https://weread.qq.com/\n", "javascript:alert(0)", "file:///etc/passwd",
        "https:///weread.qq.com", "https://"
    };
    for (size_t i = 0; i < sizeof(rejected) / sizeof(rejected[0]); ++i)
        assert(!is_official_origin(rejected[i]));
}

static void check_navigation(App *app, const char *uri, void *frame, bool allowed)
{
    request_uri = uri;
    decision_used = decision_ignored = 0;
    assert(on_navigation(NULL, frame, NULL, NULL, NULL, app));
    assert(decision_used == allowed && decision_ignored == !allowed);
}
static void test_navigation(void)
{
    App app = {0};
    check_navigation(&app, "https://example.org/", &main_frame_value, true);
    check_navigation(&app, "http://example.org/", &main_frame_value, false);
    check_navigation(&app, "file:///etc/passwd", &main_frame_value, false);
    check_navigation(&app, "data:text/html,<p>test</p>", &main_frame_value, false);
    check_navigation(&app, "about:blank", &main_frame_value, false);
    check_navigation(&app, "about:blank", &sub_frame_value, true);
    check_navigation(&app, "data:image/png;base64,AA==", &sub_frame_value, true);
    check_navigation(&app, "https://example.org/", &sub_frame_value, true);
    check_navigation(&app, "file:///tmp/secret", &sub_frame_value, false);
    check_navigation(&app, "http://example.org/", &sub_frame_value, false);
    check_navigation(&app, "custom:exit", &sub_frame_value, false);

    changed_resource = NULL;
    request_uri = "https://example.org/";
    on_resource(NULL, NULL, NULL, NULL, NULL, &app);
    assert(!changed_resource);
    request_uri = "http://example.org/";
    on_resource(NULL, NULL, NULL, NULL, NULL, &app);
    assert(!strcmp(changed_resource, "about:blank"));
    changed_resource = NULL;
    request_uri = "data:image/png;base64,AA==";
    on_resource(NULL, NULL, NULL, NULL, NULL, &app);
    assert(!changed_resource);
    on_resource(NULL, NULL, NULL, NULL, &app, &app);
    assert(!strcmp(changed_resource, "about:blank"));

    request_uri = expected_load = "https://example.org/";
    navigation_reason = 0;
    on_new_window(NULL, &main_frame_value, NULL, &app, NULL, &app);
    assert(loads == 1);
    on_new_window(NULL, &sub_frame_value, NULL, &app, NULL, &app);
    assert(loads == 1);
    navigation_reason = 5; /* Script or other non-link navigation. */
    on_new_window(NULL, &main_frame_value, NULL, &app, NULL, &app);
    assert(loads == 1);
}
static void test_action_origin(void)
{
    App app = {0};
    view_uri = frame_uri = SITE_URL;
    perform_action(&app, 2);
    assert(evaluations == 0);
    app.loaded = true;
    view_uri = "https://weread.qq.com/wrwebsimplenjlogic/login";
    frame_uri = "https://example.org/";
    perform_action(&app, 2);
    assert(evaluations == 0);
    frame_uri = view_uri;
    perform_action(&app, 2);
    assert(evaluations == 1);
    assert(strstr(executed_script, "ink.weread.qq.com"));
    assert(strstr(executed_script, "weread.qq.com"));
    assert(strstr(executed_script, "location.protocol!=='https:'"));
    assert(strstr(executed_script, "showToolbar"));
    view_uri = "https://weread.qq.com.evil/";
    perform_action(&app, 2);
    assert(evaluations == 1);
}
static void test_keys(void)
{
    KeyState state = {0};
    assert(key_press(&state, 10));
    assert(!key_press(&state, 11));
    key_release(&state, 20);
    assert(!key_press(&state, 20)); /* X11 synthetic autorepeat pair. */
    key_release(&state, 30);
    assert(key_press(&state, 31));
    key_release(&state, 40);
    assert(key_press(&state, 41));
}

static void test_mapped_key_ownership(void)
{
    App app = {0};
    app.options.mapped_input = true;
    app.options.awake_file = "/"; /* An existing local marker. */
    app.loaded = app.focused = true;
    view_uri = frame_uri = SITE_URL;
    evaluations = 0;
    KeyEvent key = {0};
    key.keyval = GDK_PAGE_DOWN;
    key.time = 100;
    reading = false;
    assert(!on_key_press(NULL, &key, &app));
    reading = true;
    ++key.time;
    assert(!on_key_press(NULL, &key, &app)); /* Pass-through repeat remains unowned. */
    ++key.time;
    assert(!on_key_release(NULL, &key, &app));
    ++key.time;
    assert(on_key_press(NULL, &key, &app));
    assert(evaluations == 1);
    reading = false;
    ++key.time;
    assert(on_key_press(NULL, &key, &app)); /* Owned repeat stays consumed. */
    assert(evaluations == 1);
    ++key.time;
    assert(on_key_release(NULL, &key, &app));
    assert(on_key_press(NULL, &key, &app)); /* X11 release/press autorepeat timestamp. */
    ++key.time;
    assert(on_key_release(NULL, &key, &app));
    ++key.time;
    assert(!on_key_press(NULL, &key, &app));
    assert(evaluations == 1);
}

static void test_menu_availability(void)
{
    App app = {0};
    for (size_t i = 0; i < 3; ++i) app.actions[i] = &test_widgets[i];
    app.loaded = true;
    view_uri = frame_uri = SITE_URL;
    menu_availability[0] = false;
    menu_availability[1] = true;
    menu_availability[2] = false;
    set_actions(&app);
    assert(!menu_sensitivity[0] && menu_sensitivity[1] && !menu_sensitivity[2]);
    menu_availability[0] = true;
    menu_availability[2] = true;
    set_actions(&app);
    assert(menu_sensitivity[0] && menu_sensitivity[1] && menu_sensitivity[2]);
    frame_uri = "https://example.org/";
    set_actions(&app);
    assert(!menu_sensitivity[0] && !menu_sensitivity[1] && !menu_sensitivity[2]);
}

static void test_document_failure(void)
{
    App app = {0};
    app.running = true;
    app.view = &main_frame_value;
    app.error_panel = &test_widgets[3];
    app.error_retry = &test_widgets[4];
    app.error_compat = &test_widgets[5];
    for (size_t i = 0; i < 3; ++i) app.actions[i] = &test_widgets[i];
    expected_load = SITE_URL;
    loads = 0;
    start_site_load(&app);
    assert(app.request_started && loads == 1 && app.load_deadline == now_us + LOAD_TIMEOUT_US);
    GError cancelled = {1, WEBKIT_NETWORK_ERROR_CANCELLED, NULL};
    assert(on_load_error(app.view, &main_frame_value, NULL, &cancelled, &app));
    assert(!app.error_visible && !stops);
    GError failed = {1, 399, NULL};
    assert(!on_load_error(app.view, &sub_frame_value, NULL, &failed, &app));
    assert(!app.error_visible && !stops);
    assert(on_load_error(app.view, &main_frame_value, NULL, &failed, &app));
    assert(app.error_visible && app.load_failed && !app.loaded && !app.load_deadline);
    assert(hidden_widget == app.view && shown_widget == app.error_panel);
    assert(focused_widget == app.error_retry && stops == 1);
    assert(!app.compat_requested && !quits);

    on_error_action(app.error_retry, &app);
    assert(!app.error_visible && !app.load_failed && loads == 2);
    assert(hidden_widget == app.error_panel && shown_widget == app.view);
    now_us = app.load_deadline;
    assert(poll_signals(&app));
    assert(app.error_visible && !app.load_deadline && stops == 2);
    on_error_action(app.error_compat, &app);
    assert(app.compat_requested && quits == 1 && EXIT_COMPAT_WINDOW == 75);
}

static void test_document_ready_before_finish(void)
{
    App app = {0};
    app.view = &main_frame_value;
    app.error_panel = &test_widgets[3];
    app.error_retry = &test_widgets[4];
    app.error_compat = &test_widgets[5];
    app.adapter_source = "reader adapter";
    for (size_t i = 0; i < 3; ++i) app.actions[i] = &test_widgets[i];
    view_uri = frame_uri = SITE_URL;
    expected_load = SITE_URL;
    evaluations = 0;
    document_ready = false;
    view_load_status = 1; /* WebKit LoadCommitted. */
    start_site_load(&app);
    on_load_start(app.view, &main_frame_value, &app);
    on_load_commit(app.view, &main_frame_value, &app);
    assert(app.committed && !app.loaded && app.load_deadline && evaluations == 0);
    document_ready = true;
    assert(poll_signals(&app));
    assert(app.loaded && app.adapter_injected && !app.load_deadline && evaluations == 1);
    on_load_finish(app.view, &main_frame_value, &app);
    assert(evaluations == 1);

    start_site_load(&app);
    document_ready = false;
    view_load_status = WEBKIT_LOAD_FIRST_VISUALLY_NON_EMPTY_LAYOUT;
    on_load_commit(app.view, &main_frame_value, &app);
    assert(app.loaded && app.adapter_injected && !app.load_deadline && evaluations == 2);

    start_site_load(&app);
    view_uri = frame_uri = "https://example.org/";
    on_load_commit(app.view, &main_frame_value, &app);
    assert(app.loaded && !app.adapter_injected && !app.load_deadline && evaluations == 2);

    start_site_load(&app);
    view_uri = frame_uri = SITE_URL;
    view_load_status = 1;
    on_load_commit(app.view, &main_frame_value, &app);
    now_us = app.load_deadline;
    assert(poll_signals(&app));
    assert(app.error_visible && !app.load_deadline && evaluations == 2);
}

static int certman_status;
static int check_certificate(void *issuer, int issuer_size, void *cert,
                             int cert_size, Bool is_server)
{
    assert(issuer && issuer_size == 1 && cert && cert_size == 1 && is_server);
    return certman_status;
}

static void test_revocation(const char *valid, const char *empty,
                            const char *malformed, const char *corrupt)
{
#ifdef __APPLE__
    void *sqlite = dlopen("/usr/lib/libsqlite3.dylib", RTLD_NOW);
#else
    void *sqlite = dlopen("libsqlite3.so.0", RTLD_NOW);
#endif
    assert(sqlite && load_sqlite_api(sqlite));
    assert(validate_revocation_database(valid));
    assert(!validate_revocation_database(empty));
    assert(!validate_revocation_database(malformed));
    assert(!validate_revocation_database(corrupt));
    assert(!validate_revocation_database("/nonexistent/weread-db"));
    dlclose(sqlite);

    char value = 1;
    stock_revocation.check = check_certificate;
    for (int status = -1; status <= 4; ++status) {
        stock_revocation.initialized = true;
        certman_status = status;
        assert(stock_certificate_revoked(&value, 1, &value, 1, 1) ==
               (status != 0 && status != 1));
    }
    assert(stock_certificate_revoked(&value, 0, &value, 1, 1));
    stock_revocation.initialized = false;
    assert(stock_certificate_revoked(&value, 1, &value, 1, 1));
}

static void test_files(const char *app_dir)
{
    char *source = read_adapter(app_dir);
    assert(source);
    assert(strstr(source, "window.WereadReader.create(document,{});"));
    assert(strstr(source, "__wereadVoyageReader.refresh();"));
    assert(strstr(source, "location.protocol!=='https:'"));
    free(source);

    char directory[] = "/tmp/weread-native-test.XXXXXX";
    assert(mkdtemp(directory));
    char *cookie = app_path(directory, "/cookies");
    char *alias = app_path(directory, "/alias");
    char *ready = app_path(directory, "/ready");
    assert(cookie && alias && ready);
    assert(secure_cookie_file(cookie));
    char *cache = private_revocation_cache(cookie);
    assert(cache);
    struct stat info;
    assert(stat(cache, &info) == 0 && S_ISDIR(info.st_mode) &&
           (info.st_mode & 0777) == 0700);
    assert(rmdir(cache) == 0);
    assert(symlink(directory, cache) == 0);
    assert(!private_revocation_cache(cookie));
    assert(unlink(cache) == 0);
    free(cache);
    assert(stat(cookie, &info) == 0 && (info.st_mode & 0777) == 0600);
    assert(symlink(cookie, alias) == 0);
    assert(!secure_cookie_file(alias));
    assert(!publish_ready(alias));
    assert(unlink(alias) == 0);
    assert(link(cookie, alias) == 0);
    assert(!secure_cookie_file(cookie));
    assert(unlink(alias) == 0);

    App app = {0};
    app.options.awake_file = ready;
    assert(!awake_for_mapping(&app));
    assert(publish_ready(ready));
    assert(awake_for_mapping(&app));
    assert(!publish_ready(ready));
    assert(unlink(ready) == 0);
    assert(!awake_for_mapping(&app));
    assert(unlink(cookie) == 0);
    assert(rmdir(directory) == 0);
    free(cookie); free(alias); free(ready);
}

static void test_options(void)
{
    Options options = {0};
    char *probe[] = {"host", "--probe", NULL};
    assert(parse_options(2, probe, &options) && options.probe);
    memset(&options, 0, sizeof(options));
    char *run[] = {
        "host", "--run", "--app-dir", "/app", "--cookie-file", "/cookies",
        "--ready-file", "/ready", "--awake-file", "/awake", "--input", "adapter", NULL
    };
    assert(parse_options(12, run, &options) && options.mapped_input);
    assert(!strcmp(options.awake_file, "/awake"));
    memset(&options, 0, sizeof(options));
    run[11] = "bad";
    assert(!parse_options(12, run, &options));
    run[11] = "system";
    memset(&options, 0, sizeof(options));
    run[3] = "relative";
    assert(!parse_options(12, run, &options));
}

int main(int argc, char **argv)
{
    assert(argc == 6);
    configure_stubs();
    test_origins();
    test_navigation();
    test_action_origin();
    test_keys();
    test_mapped_key_ownership();
    test_menu_availability();
    test_document_failure();
    test_document_ready_before_finish();
    test_revocation(argv[2], argv[3], argv[4], argv[5]);
    test_files(argv[1]);
    test_options();
    return 0;
}
