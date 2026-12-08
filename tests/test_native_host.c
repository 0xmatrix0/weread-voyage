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
void fsr_input_set_logger(FsrInput *input, void (*logger)(void *, const char *))
{
    (void)input; (void)logger;
}
static bool raw_active;
int fsr_input_set_active(FsrInput *input, int active)
{
    raw_active = input && active;
    return raw_active;
}
int fsr_input_is_active(const FsrInput *input)
{
    return input && raw_active;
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

struct FrontlightAsync {
    bool ready;
    FrontlightAsyncResult result;
};
static struct FrontlightAsync fake_frontlight;
static bool light_available = true;
static int light_level = 12;
static int light_reads, light_steps, light_sets, light_writes, light_cancels;
static FrontlightResult light_write_result = FRONTLIGHT_OK;

FrontlightAsync *frontlight_async_new(void)
{
    memset(&fake_frontlight, 0, sizeof(fake_frontlight));
    return &fake_frontlight;
}
void frontlight_async_free(FrontlightAsync *light)
{
    (void)light;
}
int frontlight_async_read(FrontlightAsync *light, unsigned token)
{
    assert(light == &fake_frontlight);
    ++light_reads;
    light->result = (FrontlightAsyncResult){token,
        light_available ? FRONTLIGHT_OK : FRONTLIGHT_UNAVAILABLE,
        light_available ? light_level : -1};
    light->ready = true;
    return 1;
}
static int fake_light_write(FrontlightAsync *light, int target, unsigned token)
{
    FrontlightResult result = light_available ? light_write_result : FRONTLIGHT_UNAVAILABLE;
    if (result != FRONTLIGHT_UNAVAILABLE && target != light_level) ++light_writes;
    if (result == FRONTLIGHT_OK) light_level = target;
    light->result = (FrontlightAsyncResult){token, result,
        result == FRONTLIGHT_UNAVAILABLE ? -1 : light_level};
    light->ready = true;
    return 1;
}
int frontlight_async_set(FrontlightAsync *light, int target, unsigned token)
{
    assert(light == &fake_frontlight);
    ++light_sets;
    return fake_light_write(light, target, token);
}
int frontlight_async_step(FrontlightAsync *light, int delta, unsigned token)
{
    assert(light == &fake_frontlight);
    ++light_steps;
    int target = light_level + delta;
    if (target < FRONTLIGHT_MIN_LEVEL || target > FRONTLIGHT_MAX_LEVEL)
        target = light_level;
    return fake_light_write(light, target, token);
}
int frontlight_async_poll(FrontlightAsync *light, FrontlightAsyncResult *result)
{
    assert(light == &fake_frontlight);
    if (!light->ready) return 0;
    *result = light->result;
    light->ready = false;
    return 1;
}
void frontlight_async_cancel(FrontlightAsync *light)
{
    assert(light == &fake_frontlight);
    ++light_cancels;
    light->ready = false;
}

static bool battery_available = true;
static int battery_percent = 67;
static int battery_reads;
int battery_read_percent(int *percent)
{
    ++battery_reads;
    if (!battery_available) return 0;
    *percent = battery_percent;
    return 1;
}

static int main_frame_value, sub_frame_value;
static int session_value, session_aborts, loads_when_aborted;
static App *retry_test_app;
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
static bool toolbar_hidden;
static const char *toolbar_label;
static bool action_result = true;
static int test_widgets[26];
static bool brightness_sensitive[2];
static char brightness_markup[128];
static char brightness_status_text[160];
static char battery_text[96];
static bool main_menu_visible, refresh_sensitive;
static int reloads;
static int js_evaluations;
static Widget *reloaded_view;
static App *refresh_test_app;
static int brightness_draws;
static int brightness_slider_width = 1080;
static int forwarded_types[16], forwarded_count;
static Widget *sized_widgets[8];
static int sized_widths[8], sized_heights[8], size_count;
static UInt fake_timer;
static bool reader_above;
static unsigned int title_changes;
static const char *window_title;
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
    if (strstr(source, "reader adapter") || strstr(source, "WereadReader.create(document"))
        toolbar_hidden = false;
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
static void reload_bypass_cache(Widget *view)
{
    ++reloads;
    reloaded_view = view;
    if (refresh_test_app) {
        assert(view == refresh_test_app->view);
        assert(!refresh_test_app->loaded && !refresh_test_app->committed);
        assert(!refresh_test_app->menu_open && !refresh_test_app->adapter_injected);
        assert(!refresh_test_app->whisper_touch_enabled && refresh_test_app->load_deadline);
    }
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
static bool is_action_script(const char *script)
{
    return strstr(script, ".bookshelf()") || strstr(script, ".contents()") ||
           strstr(script, ".restoreOriginalLayout()") ||
           strstr(script, ".hideToolbar()") || strstr(script, ".turnPage(");
}

static void *js_evaluate(void *context, void *source, void *this_object,
                         void *url, int line, void **exception)
{
    (void)context; (void)this_object; (void)url; (void)line; (void)exception;
    ++js_evaluations;
    if (is_action_script(source)) {
        ++evaluations;
        executed_script = source;
    }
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
    if (is_action_script(script)) {
        if (action_result && strstr(script, ".hideToolbar()")) toolbar_hidden = true;
        if (action_result && strstr(script, ".restoreOriginalLayout()")) toolbar_hidden = false;
        return action_result;
    }
    if (strstr(script, "isOriginalLayout()")) return toolbar_hidden;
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
    if (widget == &test_widgets[17]) brightness_sensitive[0] = sensitive;
    if (widget == &test_widgets[18]) brightness_sensitive[1] = sensitive;
    if (widget == &test_widgets[24]) refresh_sensitive = sensitive;
}
static void button_label(Widget *widget, const char *label)
{
    if (widget == &test_widgets[2]) toolbar_label = label;
}
static void queue_draw(Widget *widget)
{
    (void)widget;
    ++brightness_draws;
}
static void label_markup(Widget *widget, const char *markup)
{
    (void)widget;
    snprintf(brightness_markup, sizeof(brightness_markup), "%s", markup);
}
static void label_text(Widget *widget, const char *text)
{
    if (widget == &test_widgets[23])
        snprintf(battery_text, sizeof(battery_text), "%s", text);
    if (widget == &test_widgets[25])
        snprintf(brightness_status_text, sizeof(brightness_status_text), "%s", text);
}
static void widget_allocation(Widget *widget, Allocation *allocation)
{
    (void)widget;
    allocation->width = brightness_slider_width;
    allocation->height = BRIGHTNESS_TRACK_HEIGHT;
}
static void widget_requisition(Widget *widget, Requisition *requisition)
{
    (void)widget;
    *requisition = (Requisition){0, 0};
}
static void set_window_title(Widget *widget, const char *title)
{
    (void)widget;
    window_title = title;
    ++title_changes;
}
static void *widget_window(Widget *widget)
{
    return widget;
}
static void raise_window(void *window)
{
    (void)window;
}
static Event *copy_event(Event *event)
{
    Event *copy = malloc(sizeof(ButtonEvent));
    assert(copy);
    memcpy(copy, event, sizeof(ButtonEvent));
    return copy;
}
static void free_event(Event *event)
{
    free(event);
}
static void *ref_object(void *object)
{
    return object;
}
static void unref_object(void *object)
{
    (void)object;
}
static Bool root_coords(Event *event, double *x, double *y)
{
    (void)event; (void)x; (void)y;
    return 0;
}
static int window_origin(void *window, int *x, int *y)
{
    (void)window; (void)x; (void)y;
    return 0;
}
static Bool widget_event(Widget *widget, Event *event)
{
    (void)widget;
    assert(forwarded_count < (int)(sizeof(forwarded_types) / sizeof(forwarded_types[0])));
    forwarded_types[forwarded_count++] = ((PointerEvent *)event)->type;
    return 1;
}
static UInt add_timeout(UInt interval, Bool (*callback)(void *), void *data)
{
    (void)interval; (void)callback; (void)data;
    return ++fake_timer;
}
static Bool remove_source(UInt timer)
{
    (void)timer;
    return 1;
}
static void layout_size(Widget *widget, UInt width, UInt height)
{
    (void)widget; (void)width; (void)height;
}
static void widget_size(Widget *widget, int width, int height)
{
    assert(size_count < (int)(sizeof(sized_widgets) / sizeof(sized_widgets[0])));
    sized_widgets[size_count] = widget;
    sized_widths[size_count] = width;
    sized_heights[size_count] = height;
    ++size_count;
}
static void layout_move(Widget *layout, Widget *widget, int x, int y)
{
    (void)layout; (void)widget; (void)x; (void)y;
}
static void reader_set_above(Widget *widget, Bool above)
{
    (void)widget;
    reader_above = above;
}
static void widget_hide(Widget *widget)
{
    hidden_widget = widget;
    if (widget == &test_widgets[6]) main_menu_visible = false;
}
static void widget_show_all(Widget *widget)
{
    shown_widget = widget;
    if (widget == &test_widgets[6]) main_menu_visible = true;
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
static void *default_session(void)
{
    return &session_value;
}
static void abort_session(void *session)
{
    assert(session == &session_value);
    ++session_aborts;
    loads_when_aborted = loads;
    if (retry_test_app) {
        assert(retry_test_app->error_visible);
        GError old_error = {1, WEBKIT_NETWORK_ERROR_CANCELLED, NULL};
        assert(on_load_error(retry_test_app->view, &main_frame_value, NULL, &old_error,
                             retry_test_app));
        on_load_finish(retry_test_app->view, &main_frame_value, retry_test_app);
        assert(retry_test_app->error_visible && !retry_test_app->loaded);
    }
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
    api.webkit_web_view_reload_bypass_cache = reload_bypass_cache;
    api.webkit_web_frame_get_global_context = get_global_context;
    api.JSStringCreateWithUTF8CString = js_create;
    api.JSStringRelease = js_release;
    api.JSEvaluateScript = js_evaluate;
    api.JSValueIsBoolean = js_is_boolean;
    api.JSValueToBoolean = js_to_boolean;
    api.gtk_widget_set_sensitive = widget_sensitive;
    api.gtk_button_set_label = button_label;
    api.gtk_widget_queue_draw = queue_draw;
    api.gtk_label_set_markup = label_markup;
    api.gtk_label_set_text = label_text;
    api.gtk_widget_get_allocation = widget_allocation;
    api.gtk_widget_size_request = widget_requisition;
    api.gtk_window_set_title = set_window_title;
    api.gtk_widget_get_window = widget_window;
    api.gdk_window_raise = raise_window;
    api.gdk_event_copy = copy_event;
    api.gdk_event_free = free_event;
    api.g_object_ref = ref_object;
    api.g_object_unref = unref_object;
    api.gdk_event_get_root_coords = root_coords;
    api.gdk_window_get_origin = window_origin;
    api.gtk_widget_event = widget_event;
    api.g_timeout_add = add_timeout;
    api.g_source_remove = remove_source;
    api.gtk_layout_set_size = layout_size;
    api.gtk_widget_set_size_request = widget_size;
    api.gtk_layout_move = layout_move;
    api.gtk_event_box_set_above_child = reader_set_above;
    api.gtk_widget_hide = widget_hide;
    api.gtk_widget_show_all = widget_show_all;
    api.gtk_widget_show = widget_show_all;
    api.gtk_widget_grab_focus = widget_focus;
    api.webkit_web_view_stop_loading = stop_loading;
    api.webkit_get_default_session = default_session;
    api.soup_session_abort = abort_session;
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

    app.resources_configured = true;
    resource_diagnostics_begin(&app.resources, true, 0);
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
    assert(app.resources.counts[RESOURCE_BLOCK_HTTP] == 1);
    assert(app.resources.counts[RESOURCE_BLOCK_REDIRECT] == 1);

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
    app.original_layout = true;
    app.actions[2] = &test_widgets[2];
    toolbar_hidden = false;
    view_uri = frame_uri = SITE_URL;
    perform_action(&app, 2);
    assert(evaluations == 0);
    app.loaded = true;
    view_uri = "https://weread.qq.com/wrwebsimplenjlogic/reader";
    frame_uri = "https://example.org/";
    perform_action(&app, 2);
    assert(evaluations == 0);
    frame_uri = view_uri;
    perform_action(&app, 2);
    assert(evaluations == 1);
    assert(strstr(executed_script, "ink.weread.qq.com"));
    assert(strstr(executed_script, "weread.qq.com"));
    assert(strstr(executed_script, "location.protocol!=='https:'"));
    assert(strstr(executed_script, "hideToolbar"));
    assert(!app.original_layout && toolbar_hidden);
    assert(!strcmp(toolbar_label, "恢复底栏"));
    perform_action(&app, 2);
    assert(evaluations == 2 && app.original_layout && !toolbar_hidden);
    assert(strstr(executed_script, "restoreOriginalLayout"));
    assert(!strcmp(toolbar_label, "隐藏底栏"));
    action_result = false;
    perform_action(&app, 2);
    assert(evaluations == 3 && app.original_layout && !toolbar_hidden);
    action_result = true;
    /* The user saw Restore, but the site has already restored its toolbar. */
    app.original_layout = false;
    perform_action(&app, 2);
    assert(evaluations == 4 && app.original_layout && !toolbar_hidden);
    assert(strstr(executed_script, "restoreOriginalLayout"));
    view_uri = "https://weread.qq.com.evil/";
    perform_action(&app, 2);
    assert(evaluations == 4 && app.original_layout);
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
    toolbar_hidden = false;
    set_actions(&app);
    assert(!menu_sensitivity[0] && menu_sensitivity[1] && !menu_sensitivity[2]);
    toolbar_hidden = true;
    set_actions(&app);
    assert(menu_sensitivity[2] && !strcmp(toolbar_label, "恢复底栏"));
    toolbar_hidden = false;
    menu_availability[0] = true;
    menu_availability[2] = true;
    set_actions(&app);
    assert(menu_sensitivity[0] && menu_sensitivity[1] && menu_sensitivity[2]);
    assert(!strcmp(toolbar_label, "隐藏底栏"));
    frame_uri = "https://example.org/";
    set_actions(&app);
    assert(!menu_sensitivity[0] && !menu_sensitivity[1] && !menu_sensitivity[2]);
}

static void test_mapping_gate(void)
{
    App app = {0};
    PagePressPreference unknown = PAGEPRESS_PREFERENCE_UNKNOWN;
    view_uri = frame_uri = SITE_URL;
    assert(mapping_gate(&app, true, true, unknown) == INPUT_GATE_UNFOCUSED);
    app.focused = true;
    app.menu_open = true;
    assert(mapping_gate(&app, true, true, unknown) == INPUT_GATE_MENU);
    app.menu_open = false;
    assert(mapping_gate(&app, false, true, unknown) == INPUT_GATE_AWAKE_UNCONFIRMED);
    assert(mapping_gate(&app, true, true, PAGEPRESS_PREFERENCE_DISABLED) ==
           INPUT_GATE_PREFERENCE_DISABLED);
    assert(mapping_gate(&app, true, false, unknown) == INPUT_GATE_DOCUMENT_UNVERIFIED);
    app.loaded = true;
    menu_availability[2] = false;
    assert(mapping_gate(&app, true, false, unknown) == INPUT_GATE_CONTROLS_UNRECOGNIZED);
    menu_availability[2] = true;
    assert(mapping_gate(&app, true, false, unknown) == INPUT_GATE_CONTROLS_UNAVAILABLE);
    assert(mapping_gate(&app, true, true, unknown) == INPUT_GATE_READY);
}

static void test_reader_diagnostic_codes(void)
{
    App app = {0};
    bool ready = false;
    assert(decode_reader_status(&app, 142407.0, &ready) && ready);
    assert(app.adapter_status_known && app.adapter_status_code == 42407);
    assert(decode_reader_status(&app, 10003.0, &ready) && !ready);
    assert(app.adapter_status_code == 10003);
    assert(!decode_reader_status(&app, -1.0, &ready));
    assert(!decode_reader_status(&app, 200000.0, &ready));
    assert(!decode_reader_status(&app, 14000.5, &ready));
    assert(!decode_reader_status(&app, 13900.0, &ready));
}

static void test_whisper_touch_title(void)
{
    App app = {0};
    app.options.awake_file = "/";
    app.focused = app.loaded = true;
    view_uri = frame_uri = SITE_URL;
    reading = true;
    title_changes = 0;
    assert(poll_reader(&app)); /* Native/system input also requests stock routing. */
    assert(app.whisper_touch_enabled && title_changes == 1);
    assert(!strcmp(window_title, APP_TITLE_WT_ON));
    assert(poll_reader(&app) && title_changes == 1);
    app.menu_open = true;
    assert(poll_reader(&app));
    assert(!app.whisper_touch_enabled && title_changes == 2);
    assert(!strcmp(window_title, APP_TITLE_WT_OFF));
    app.menu_open = false;
    assert(poll_reader(&app) && app.whisper_touch_enabled && title_changes == 3);
    app.focused = false;
    assert(poll_reader(&app) && !app.whisper_touch_enabled && title_changes == 4);
    app.focused = true;
    reading = false;
    assert(poll_reader(&app) && title_changes == 4);
    reading = true;
    app.options.awake_file = "/nonexistent/weread-awake";
    assert(poll_reader(&app) && title_changes == 4);
}

static void setup_menu_app(App *app)
{
    app->view = &main_frame_value;
    app->menu = &test_widgets[6];
    app->menu_handle = &test_widgets[7];
    app->menu_close = &test_widgets[8];
    app->menu_exit = &test_widgets[9];
    app->reader_area = &test_widgets[10];
    app->hotspot = &test_widgets[11];
    app->handle_box = &test_widgets[12];
    app->layout = &test_widgets[13];
    for (size_t i = 0; i < 3; ++i) app->actions[i] = &test_widgets[i];
    app->focused = true;
    app->running = true;
    app->viewport_width = 1080;
    app->viewport_height = 1440;
    view_uri = frame_uri = SITE_URL;
}

static void test_battery_menu(void)
{
    App app = {0};
    setup_menu_app(&app);
    app.battery_label = &test_widgets[23];
    app.loaded = true;
    battery_available = true;
    battery_percent = 67;
    battery_reads = 0;
    main_menu_visible = false;

    update_native_entry(&app);
    assert(!main_menu_visible && battery_reads == 0);
    show_menu(&app);
    assert(app.menu_open && main_menu_visible && battery_reads == 1);
    assert(!strcmp(battery_text, "电量 67%") && app.battery_percent == 67);
    show_menu(&app);
    assert(battery_reads == 1);
    hide_menu(&app);
    assert(!main_menu_visible);

    battery_percent = 0;
    show_menu(&app);
    assert(battery_reads == 2 && !strcmp(battery_text, "电量 0%") && app.battery_percent == 0);
    hide_menu(&app);
    battery_percent = 100;
    show_menu(&app);
    assert(battery_reads == 3 && !strcmp(battery_text, "电量 100%") && app.battery_percent == 100);
    hide_menu(&app);

    battery_percent = 101; /* Reject even if a backend reports success. */
    show_menu(&app);
    assert(!strcmp(battery_text, "电量 —") && app.battery_percent == -1);
    hide_menu(&app);
    battery_available = false;
    show_menu(&app);
    assert(main_menu_visible && !strcmp(battery_text, "电量 —"));
    /* The status line and protected gap consume taps without an action. */
    assert(on_menu_panel_pointer(app.menu, NULL, &app));
    assert(on_menu_panel_pointer(app.menu, NULL, &app));
    assert(app.menu_open && main_menu_visible);
    assert(on_reader_area_press(app.reader_area, NULL, &app));
    assert(on_reader_area_release(app.reader_area, NULL, &app));
    assert(!app.menu_open && !main_menu_visible);
    battery_available = true;
    battery_percent = 67;
}

static void test_menu_geometry(void)
{
    assert(ui_px(1080, HANDLE_WIDTH, 48) == 96);
    assert(ui_px(1080, HANDLE_HEIGHT, 48) == 96);
    assert(ui_px(600, HANDLE_WIDTH, 48) == 53);
    assert(ui_px(400, HANDLE_WIDTH, 48) == 48);
    const int dimensions[][3] = {{1080, 1440, 412}, {800, 1003, 292}, {600, 900, 248}};
    for (size_t i = 0; i < sizeof(dimensions) / sizeof(dimensions[0]); ++i) {
        int width = dimensions[i][0], height = dimensions[i][1];
        int battery_width = ui_px(width, 180, 80);
        MenuGeometry geometry = main_menu_geometry(width, height, 4, 0, 0, 0,
            menu_exit_frame_width(width, ui_px(width, 152, 72)), battery_width, ui_px(width, 30, 16));
        assert(geometry.total_height == dimensions[i][2]);
        assert(geometry.footer_y > height / 5);
        assert(geometry.exit.x - geometry.refresh.width >= (width + 2) / 3);
        assert(geometry.exit.x + geometry.exit.width == width);
        assert(geometry.actions[0].x == 0 && geometry.actions[3].x + geometry.actions[3].width == width);
        assert(geometry.actions[0].y == geometry.status_height && geometry.actions[3].y == geometry.status_height);
        assert(geometry.battery.width == battery_width);
        assert(geometry.battery_icon.x + geometry.battery_icon.width == width - ui_px(width, 40, 8));
        assert(geometry.battery.x + geometry.battery.width < geometry.battery_icon.x);
    }
    MenuGeometry large = main_menu_geometry(600, 900, 2, 80, 130, 90,
        menu_exit_frame_width(600, 240), 220, 80);
    assert(large.status_height >= 80 && large.row_height > 130 && large.footer_height > 90);
    assert(large.actions[0].x == 0 && large.actions[1].x == 300);
    assert(large.actions[2].x == 0 && large.actions[2].y == large.status_height + large.row_height);
    assert(large.footer_y > 900 / 5 && large.exit.x - large.refresh.width >= 200);
}

static void setup_refresh_app(App *app)
{
    setup_menu_app(app);
    app->menu_refresh = &test_widgets[24];
    app->battery_label = &test_widgets[23];
    app->error_panel = &test_widgets[3];
    app->error_retry = &test_widgets[4];
    app->error_compat = &test_widgets[5];
    app->adapter_source = "reader adapter";
    app->options.mapped_input = true;
    app->options.awake_file = "/";
}

static void test_native_menu(void)
{
    App app = {0};
    setup_menu_app(&app);
    evaluations = 0;
    update_native_entry(&app);
    assert(app.handle_visible && !app.hotspot_visible);

    /* The compact handle and exit work independently of recognized content. */
    on_menu_handle(app.menu_handle, &app);
    assert(app.menu_open && reader_above && shown_widget == app.menu);
    assert(!menu_sensitivity[0] && !menu_sensitivity[1] && !menu_sensitivity[2]);
    assert(on_reader_area_press(app.reader_area, NULL, &app));
    assert(on_reader_area_release(app.reader_area, NULL, &app));
    assert(!app.menu_open && !reader_above && focused_widget == app.view);
    assert(app.handle_visible && !app.hotspot_visible);
    assert(!on_reader_area_press(app.reader_area, NULL, &app));
    assert(!on_reader_area_release(app.reader_area, NULL, &app));

    on_menu_handle(app.menu_handle, &app);
    on_menu_action(app.menu_close, &app);
    assert(!app.menu_open && evaluations == 0);
    app.loaded = true;
    menu_availability[0] = menu_availability[1] = menu_availability[2] = true;
    update_native_entry(&app);
    assert(app.hotspot_visible && !app.handle_visible);
    on_menu_handle(app.menu_handle, &app);
    assert(menu_sensitivity[0] && menu_sensitivity[1] && menu_sensitivity[2]);
    on_menu_action(app.actions[0], &app);
    assert(!app.menu_open && evaluations == 1 && strstr(executed_script, ".bookshelf()"));

    on_menu_handle(app.menu_handle, &app);
    on_focus_out(app.window, NULL, &app);
    assert(!app.menu_open && !reader_above && !app.hotspot_visible);
    app.loaded = false;
    on_menu_handle(app.menu_handle, &app);
    int old_quits = quits;
    on_menu_action(app.menu_exit, &app);
    assert(!app.menu_open && quits == old_quits + 1);
    quits = old_quits;
}

static ButtonEvent pointer_event(int type, uint32_t time, double x, double y)
{
    ButtonEvent event = {0};
    event.pointer.type = type;
    event.pointer.time = time;
    event.pointer.x = x;
    event.pointer.y = y;
    event.button = 1;
    return event;
}

static void test_hotspot(void)
{
    App app = {0};
    setup_menu_app(&app);
    app.loaded = true;
    menu_availability[2] = true;
    update_native_entry(&app);
    assert(app.hotspot_visible);
    forwarded_count = 0;
    ButtonEvent press = pointer_event(GDK_BUTTON_PRESS, 100, 500, 287);
    ButtonEvent release = pointer_event(GDK_BUTTON_RELEASE, 150, 500, 287);
    assert(on_hotspot_press(app.hotspot, &press, &app));
    assert(on_hotspot_release(app.hotspot, &release, &app));
    assert(app.menu_open && !app.hotspot_visible && forwarded_count == 0);
    hide_menu(&app);
    assert(app.hotspot_visible);

    int before_guard = evaluations;
    press = pointer_event(GDK_BUTTON_PRESS, 1000, 200, 50);
    release = pointer_event(GDK_BUTTON_RELEASE, 1600, 200, 50);
    assert(on_hotspot_press(app.hotspot, &press, &app));
    assert(!on_hotspot_hold(&app));
    assert(on_hotspot_release(app.hotspot, &release, &app));
    assert(!app.menu_open && forwarded_count == 2);
    assert(forwarded_types[0] == GDK_BUTTON_PRESS && forwarded_types[1] == GDK_BUTTON_RELEASE);
    assert(evaluations == before_guard + 1 && strstr(executed_script, "addEventListener('click'"));

    forwarded_count = 0;
    press = pointer_event(GDK_BUTTON_PRESS, 2000, 200, 50);
    ButtonEvent motion = pointer_event(3, 2050, 250, 400);
    release = pointer_event(GDK_BUTTON_RELEASE, 2100, 250, 400);
    assert(on_hotspot_press(app.hotspot, &press, &app));
    assert(on_hotspot_motion(app.hotspot, &motion.pointer, &app));
    assert(on_hotspot_release(app.hotspot, &release, &app));
    assert(!app.menu_open && forwarded_count == 3);
    assert(forwarded_types[0] == GDK_BUTTON_PRESS && forwarded_types[1] == 3 &&
           forwarded_types[2] == GDK_BUTTON_RELEASE);

    forwarded_count = 0;
    press = pointer_event(GDK_BUTTON_PRESS, 3000, 500, 287);
    release = pointer_event(GDK_BUTTON_RELEASE, 3050, 500, 288);
    assert(on_hotspot_press(app.hotspot, &press, &app));
    assert(on_hotspot_release(app.hotspot, &release, &app));
    assert(!app.menu_open && forwarded_count == 2); /* Outside strict boundary. */

    forwarded_count = 0;
    press = pointer_event(GDK_BUTTON_PRESS, 4000, 200, 30);
    release = pointer_event(GDK_BUTTON_RELEASE, 4100, 200, 30);
    assert(on_hotspot_press(app.hotspot, &press, &app));
    ++app.document_epoch;
    assert(on_hotspot_release(app.hotspot, &release, &app));
    assert(!app.menu_open && forwarded_count == 0);
    app.original_layout = true;
    update_native_entry(&app);
    assert(app.hotspot_visible); /* Restoring the website toolbar does not disable it. */

    /* A newly visible overlay between poll and press receives the tap normally. */
    forwarded_count = 0;
    before_guard = evaluations;
    menu_availability[2] = false;
    press = pointer_event(GDK_BUTTON_PRESS, 5000, 400, 80);
    release = pointer_event(GDK_BUTTON_RELEASE, 5050, 400, 80);
    assert(on_hotspot_press(app.hotspot, &press, &app));
    assert(on_hotspot_release(app.hotspot, &release, &app));
    assert(!app.menu_open && forwarded_count == 2 && evaluations == before_guard);
    assert(!app.hotspot_visible && app.handle_visible);

    /* A state change after an intercepted press never replays into the overlay. */
    menu_availability[2] = true;
    update_native_entry(&app);
    forwarded_count = 0;
    press = pointer_event(GDK_BUTTON_PRESS, 6000, 400, 80);
    release = pointer_event(GDK_BUTTON_RELEASE, 6050, 400, 80);
    assert(on_hotspot_press(app.hotspot, &press, &app));
    menu_availability[2] = false;
    assert(on_hotspot_release(app.hotspot, &release, &app));
    assert(!app.menu_open && forwarded_count == 0 && app.handle_visible);

    size_count = 0;
    size_reader_layout(&app, 800, 1003);
    assert(size_count == 4);
    assert(sized_widgets[0] == app.reader_area && sized_widths[0] == 800 && sized_heights[0] == 1003);
    assert(sized_widgets[1] == app.hotspot && sized_widths[1] == 800 && sized_heights[1] == 200);
    assert(sized_widgets[2] == app.menu && sized_heights[2] == app.menu_geometry.total_height);
    assert(sized_widgets[3] == app.handle_box && sized_widths[3] == ui_px(800, HANDLE_WIDTH, 48));
}

static void test_brightness_panel(void)
{
    App app = {0};
    setup_refresh_app(&app);
    app.brightness_panel = &test_widgets[14];
    app.menu_brightness = &test_widgets[15];
    app.brightness_back = &test_widgets[16];
    app.brightness_minus = &test_widgets[17];
    app.brightness_plus = &test_widgets[18];
    app.brightness_exit = &test_widgets[19];
    app.brightness_label = &test_widgets[20];
    app.brightness_track = &test_widgets[21];
    app.brightness_status = &test_widgets[25];
    app.loaded = true;
    app.options.mapped_input = true;
    app.options.awake_file = "/";
    light_available = true;
    light_level = 12;
    light_reads = light_steps = light_sets = light_writes = light_cancels = 0;
    light_write_result = FRONTLIGHT_OK;

    show_menu(&app);
    assert(main_menu_visible);
    on_menu_action(app.menu_brightness, &app);
    assert(app.menu_open && app.brightness_open && shown_widget == app.brightness_panel);
    assert(!main_menu_visible);
    assert(reader_above && app.brightness_pending && !app.brightness_known);
    assert(strstr(brightness_markup, "—") && !strcmp(brightness_status_text, "读取中…") &&
           app.brightness_display == -1);
    assert(!brightness_sensitive[0] && !brightness_sensitive[1]);
    assert(light_reads == 1 && light_writes == 0);
    poll_brightness(&app);
    assert(app.brightness_known && !app.brightness_pending && app.brightness_level == 12);
    assert(!strcmp(brightness_markup, "12 / 24") && !strcmp(brightness_status_text, "已应用 12") &&
           app.brightness_display == 12);
    assert(brightness_sensitive[0] && brightness_sensitive[1]);

    on_brightness_action(app.brightness_minus, &app);
    assert(light_steps == 1 && app.brightness_level == 12 && app.brightness_target == 11);
    assert(app.brightness_pending && !strcmp(brightness_markup, "12 / 24") &&
           !strcmp(brightness_status_text, "目标 11 · 回读中"));
    on_brightness_action(app.brightness_plus, &app); /* No wait for the previous result. */
    assert(light_steps == 2 && app.brightness_target == 12 && light_writes == 2);
    poll_brightness(&app);
    assert(app.brightness_level == 12 && !app.brightness_pending);

    BrightnessGeometry panel = brightness_geometry(1080);
    finish_brightness_geometry(&panel, 1080);
    brightness_slider_width = panel.slider_width;
    BrightnessTrack geometry = brightness_track_geometry(1080, panel.slider_width, panel.row);
    assert(geometry.x == 12 && geometry.width == 672 && geometry.center_y == 48 &&
           geometry.thumb_width == 24 && geometry.thumb_height == 64 && geometry.major_tick == 24);
    ButtonEvent press = pointer_event(GDK_BUTTON_PRESS, 100, brightness_track_x(geometry, 6), 20);
    ButtonEvent motion = pointer_event(3, 200, brightness_track_x(geometry, 18), 20);
    ButtonEvent release = pointer_event(GDK_BUTTON_RELEASE, 300, brightness_track_x(geometry, 18), 20);
    assert(on_brightness_press(app.brightness_track, &press, &app));
    assert(app.brightness_dragging && app.brightness_display == 6 && light_sets == 0);
    assert(!strcmp(brightness_markup, "<u>6 / 24</u>") &&
           !strcmp(brightness_status_text, "预览 6 · 松手应用"));
    assert(on_brightness_motion(app.brightness_track, &motion.pointer, &app));
    assert(app.brightness_display == 18 && light_sets == 0 && light_writes == 2);
    int draws = brightness_draws;
    assert(on_brightness_motion(app.brightness_track, &motion.pointer, &app));
    assert(brightness_draws == draws); /* Same logical preview does not redraw. */
    assert(on_brightness_release(app.brightness_track, &release, &app));
    assert(!app.brightness_dragging && app.brightness_target == 18 && app.brightness_pending);
    assert(light_sets == 1 && light_writes == 3 && !strcmp(brightness_markup, "12 / 24") &&
           !strcmp(brightness_status_text, "目标 18 · 回读中"));
    assert(on_brightness_release(app.brightness_track, &release, &app));
    assert(light_sets == 1);
    poll_brightness(&app);
    assert(app.brightness_level == 18 && !app.brightness_pending &&
           !strcmp(brightness_markup, "18 / 24") && !strcmp(brightness_status_text, "已应用 18"));

    /* PagePress stays blocked for the whole child panel. */
    evaluations = 0;
    KeyEvent key = {0};
    key.keyval = GDK_PAGE_DOWN;
    key.time = 1000;
    assert(on_key_press(NULL, &key, &app));
    key.time++;
    assert(on_key_release(NULL, &key, &app));
    assert(evaluations == 0 && app.brightness_open);

    /* Closing while a completion is waiting cannot update a hidden widget. */
    on_brightness_action(app.brightness_plus, &app);
    assert(app.brightness_pending);
    unsigned stale_token = app.brightness_latest_token;
    on_brightness_action(app.brightness_back, &app);
    assert(app.menu_open && !app.brightness_open && shown_widget == app.menu && reader_above);
    assert(main_menu_visible);
    assert(light_cancels == 1);
    draws = brightness_draws;
    fake_frontlight.result = (FrontlightAsyncResult){stale_token, FRONTLIGHT_OK, 19};
    fake_frontlight.ready = true;
    poll_brightness(&app);
    assert(brightness_draws == draws);
    on_menu_action(app.menu_brightness, &app);
    assert(app.brightness_open && app.brightness_pending && app.brightness_latest_token != stale_token);
    poll_brightness(&app);
    assert(app.brightness_level == 19);
    assert(on_reader_area_press(app.reader_area, NULL, &app));
    assert(on_reader_area_release(app.reader_area, NULL, &app));
    assert(!app.menu_open && !app.brightness_open);
    show_menu(&app);
    assert(app.menu_open && !app.brightness_open && shown_widget == app.menu);

    light_level = FRONTLIGHT_MIN_LEVEL;
    on_menu_action(app.menu_brightness, &app);
    poll_brightness(&app);
    assert(!brightness_sensitive[0] && brightness_sensitive[1]);
    int old_steps = light_steps;
    on_brightness_action(app.brightness_minus, &app);
    assert(light_steps == old_steps);
    press = pointer_event(GDK_BUTTON_PRESS, 500, 0, 20);
    release = pointer_event(GDK_BUTTON_RELEASE, 600, 2000, 20);
    assert(on_brightness_press(app.brightness_track, &press, &app));
    assert(on_brightness_release(app.brightness_track, &release, &app));
    assert(app.brightness_target == FRONTLIGHT_MAX_LEVEL && !brightness_sensitive[1]);
    poll_brightness(&app);
    assert(app.brightness_level == FRONTLIGHT_MAX_LEVEL);

    light_write_result = FRONTLIGHT_DIFFERENT;
    on_brightness_action(app.brightness_minus, &app);
    poll_brightness(&app);
    assert(app.brightness_level == FRONTLIGHT_MAX_LEVEL &&
           !strcmp(brightness_status_text, "目标 23 · 系统回读 24"));
    light_available = false;
    on_brightness_action(app.brightness_back, &app);
    on_menu_action(app.menu_brightness, &app);
    poll_brightness(&app);
    assert(app.brightness_open && !app.brightness_known && strstr(brightness_markup, "—") &&
           !strcmp(brightness_status_text, "无法读取本机亮度"));
    app.options.mode = RUN_MODE_NORMAL;
    render_brightness(&app);
    assert(strstr(brightness_status_text, "可用 Kindle 快捷设置调节"));
    assert(!brightness_sensitive[0] && !brightness_sensitive[1]);
    int old_sets = light_sets;
    assert(on_brightness_press(app.brightness_track, &press, &app));
    assert(on_brightness_release(app.brightness_track, &release, &app));
    assert(light_sets == old_sets);
    int old_quits = quits;
    on_brightness_action(app.brightness_exit, &app);
    assert(!app.menu_open && quits == old_quits + 1);
    quits = old_quits;
    frontlight_async_free(app.frontlight);
    light_available = true;
    assert(brightness_position(-10, panel.slider_width, 1080) == FRONTLIGHT_MIN_LEVEL);
    assert(brightness_position(2000, panel.slider_width, 1080) == FRONTLIGHT_MAX_LEVEL);
    assert(brightness_position(10, 0, 1080) == -1);
}

static void test_brightness_geometry(void)
{
    const int widths[] = {1080, 800, 600};
    for (size_t i = 0; i < sizeof(widths) / sizeof(widths[0]); ++i) {
        int width = widths[i];
        BrightnessGeometry panel = brightness_geometry(width);
        finish_brightness_geometry(&panel, width);
        if (width == 1080) assert(panel.panel == BRIGHTNESS_PANEL_HEIGHT);
        assert(panel.side >= 48 && panel.header >= 48 && panel.footer >= 48);
        assert(panel.slider_x > panel.margin + panel.side && panel.slider_width > 0);
        assert(panel.exit_x + panel.exit_width == width);
        assert(panel.footer_y >= panel.slider_y + panel.row + panel.gap);
        BrightnessTrack track = brightness_track_geometry(width, panel.slider_width, panel.row);
        assert(track.major_tick > track.minor_tick && track.thumb_height > track.major_tick);
        int previous = -1;
        for (int level = FRONTLIGHT_MIN_LEVEL; level <= FRONTLIGHT_MAX_LEVEL; ++level) {
            int x = brightness_track_x(track, level);
            assert(x > previous && brightness_position(x, panel.slider_width, width) == level);
            previous = x;
        }
        assert(track.x - track.thumb_width / 2 >= 0);
        assert(previous + track.thumb_width / 2 < panel.slider_width);
    }
}

static void test_document_failure(void)
{
    App app = {0};
    app.running = true;
    app.view = &main_frame_value;
    app.reader_area = app.view;
    app.layout = app.view;
    app.menu = &test_widgets[6];
    app.error_panel = &test_widgets[3];
    app.error_retry = &test_widgets[4];
    app.error_compat = &test_widgets[5];
    app.error_exit = &test_widgets[25];
    for (size_t i = 0; i < 3; ++i) app.actions[i] = &test_widgets[i];
    expected_load = SITE_URL;
    loads = 0;
    session_aborts = 0;
    start_site_load(&app);
    assert(app.request_started && loads == 1 && app.load_deadline == now_us + LOAD_TIMEOUT_US);
    assert(session_aborts == 0);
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

    retry_test_app = &app;
    on_error_action(app.error_retry, &app);
    retry_test_app = NULL;
    assert(!app.error_visible && !app.load_failed && loads == 2);
    assert(session_aborts == 1 && loads_when_aborted == 1);
    assert(hidden_widget == app.error_panel && shown_widget == app.view);
    /* A late finish from the cancelled attempt is not proof of a new
     * document, even if WebKit still reports the previous HTTPS URI. */
    view_uri = frame_uri = SITE_URL;
    on_load_finish(app.view, &main_frame_value, &app);
    assert(!app.loaded && !app.committed && app.load_deadline);
    now_us = app.load_deadline;
    assert(poll_signals(&app));
    assert(app.error_visible && !app.load_deadline && stops == 2);
    on_error_action(app.error_compat, &app);
    assert(app.compat_requested && quits == 1 && EXIT_COMPAT_WINDOW == 75);
    app.compat_requested = false;
    on_error_action(app.error_exit, &app);
    assert(!app.compat_requested && quits == 2);
    quits = 1;
}

static void test_document_ready_before_finish(void)
{
    App app = {0};
    app.view = &main_frame_value;
    app.reader_area = app.view;
    app.layout = app.view;
    app.menu = &test_widgets[6];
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
    on_load_finish(app.view, &main_frame_value, &app);
    assert(!app.loaded && !app.committed && app.load_deadline && evaluations == 0);
    on_load_commit(app.view, &main_frame_value, &app);
    assert(app.committed && !app.loaded && app.load_deadline && evaluations == 0);
    document_ready = true;
    assert(poll_signals(&app));
    assert(app.loaded && app.adapter_injected && !app.load_deadline && evaluations == 1);
    on_load_finish(app.view, &main_frame_value, &app);
    assert(evaluations == 1);

    app.original_layout = false;
    toolbar_hidden = true;
    start_site_load(&app);
    document_ready = false;
    view_load_status = WEBKIT_LOAD_FIRST_VISUALLY_NON_EMPTY_LAYOUT;
    on_load_commit(app.view, &main_frame_value, &app);
    assert(app.loaded && app.adapter_injected && !app.load_deadline && evaluations == 2);
    assert(executed_script == app.adapter_source && app.original_layout && !toolbar_hidden);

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

static void test_refresh_menu(void)
{
    App app = {0};
    setup_refresh_app(&app);
    size_count = 0;
    size_reader_layout(&app, 1077, 1440);
    assert(size_count == 4);
    assert(sized_widgets[0] == app.reader_area && sized_widths[0] == 1077);
    assert(sized_widgets[2] == app.menu && sized_widths[2] == 1077);
    assert(app.menu_geometry.refresh.width == 359 && app.menu_geometry.refresh.y > 1440 / 5);
    assert(app.menu_geometry.exit.x - app.menu_geometry.refresh.width >= 359);

    /* The native shell opens even before the first valid URI arrives. */
    view_uri = frame_uri = "about:blank";
    reloads = 0;
    int old_loads = loads;
    show_menu(&app);
    assert(main_menu_visible && !refresh_sensitive);
    on_menu_action(app.menu_refresh, &app);
    assert(app.menu_open && reloads == 0 && loads == old_loads);
    assert(on_reader_area_press(app.reader_area, NULL, &app));
    assert(on_reader_area_release(app.reader_area, NULL, &app));
    assert(!app.menu_open && !main_menu_visible);

    /* A first-party SPA may have a newer fragment in the WebView URI. */
    const char book[] = "https://ink.weread.qq.com/book?chapter=4#position";
    view_uri = book;
    frame_uri = "https://ink.weread.qq.com/book?chapter=4";
    app.request_started = app.committed = app.loaded = app.adapter_injected = true;
    app.whisper_touch_enabled = true;
    app.document_epoch = 7;
    show_menu(&app);
    assert(main_menu_visible && refresh_sensitive);
    int old_evaluations = js_evaluations;
    int old_aborts = session_aborts;
    refresh_test_app = &app;
    on_menu_action(app.menu_refresh, &app);
    assert(reloaded_view == app.view && reloads == 1 && loads == old_loads);
    assert(!app.menu_open && !main_menu_visible && !reader_above);
    assert(!app.loaded && !app.committed && !app.adapter_injected && !app.whisper_touch_enabled);
    assert(app.document_epoch > 7 && app.load_deadline == now_us + LOAD_TIMEOUT_US);
    assert(!strcmp(app.refresh_retry_uri, book));
    assert(js_evaluations == old_evaluations && session_aborts == old_aborts);
    assert(mapping_gate(&app, true, true, PAGEPRESS_PREFERENCE_ENABLED) ==
           INPUT_GATE_DOCUMENT_UNVERIFIED);
    on_load_finish(app.view, &main_frame_value, &app);
    assert(!app.loaded && app.load_deadline);
    GError cancelled = {1, WEBKIT_NETWORK_ERROR_CANCELLED, NULL};
    assert(on_load_error(app.view, &main_frame_value, book, &cancelled, &app));
    assert(!app.error_visible);

    /* Before body readiness, the fallback menu can refresh the same page. */
    on_load_start(app.view, &main_frame_value, &app);
    view_load_status = 1;
    document_ready = false;
    on_load_commit(app.view, &main_frame_value, &app);
    assert(app.committed && !app.loaded && app.load_deadline && app.handle_visible);
    on_menu_handle(app.menu_handle, &app);
    assert(refresh_sensitive && main_menu_visible);
    old_evaluations = js_evaluations;
    ++now_us;
    on_menu_action(app.menu_refresh, &app);
    assert(reloads == 2 && app.load_deadline == now_us + LOAD_TIMEOUT_US);
    assert(js_evaluations == old_evaluations && session_aborts == old_aborts);
    refresh_test_app = NULL;

    /* A failed refresh retries that exact book using the existing WebView
     * even if WebKit subsequently reports a blank document. */
    GError failed = {1, 399, NULL};
    assert(on_load_error(app.view, &main_frame_value, book, &failed, &app));
    assert(app.error_visible && !app.load_deadline && !strcmp(app.refresh_retry_uri, book));
    view_uri = frame_uri = "about:blank";
    expected_load = book;
    on_error_action(app.error_retry, &app);
    assert(!app.error_visible && loads == old_loads + 1 && session_aborts == old_aborts + 1);
    assert(!app.loaded && !app.committed && app.load_deadline);
    on_load_finish(app.view, &main_frame_value, &app);
    assert(!app.loaded && app.refresh_retry_uri);
    view_uri = frame_uri = book;
    on_load_start(app.view, &main_frame_value, &app);
    on_load_commit(app.view, &main_frame_value, &app);
    document_ready = true;
    assert(poll_signals(&app));
    assert(app.loaded && app.adapter_injected && !app.load_deadline && !app.refresh_retry_uri);
}

static void test_refresh_origins(void)
{
    App app = {0};
    setup_refresh_app(&app);
    app.request_started = true;
    const char *invalid[][2] = {
        {NULL, NULL}, {"about:blank", "about:blank"},
        {"https://example.org/", "https://example.org/"},
        {SITE_URL, "https://example.org/"},
        {"https://ink.weread.qq.com.evil/", SITE_URL},
        {"http://ink.weread.qq.com/", SITE_URL}
    };
    int old_loads = loads, old_reloads = reloads;
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        view_uri = invalid[i][0];
        frame_uri = invalid[i][1];
        show_menu(&app);
        assert(!refresh_sensitive);
        on_menu_action(app.menu_refresh, &app);
        assert(app.menu_open && !app.refresh_retry_uri && loads == old_loads && reloads == old_reloads);
        hide_menu(&app);
    }
    /* A known provisional first-party target can be restarted even while
     * the main frame has only its initial blank URI. */
    view_uri = expected_load = SITE_URL;
    frame_uri = "about:blank";
    show_menu(&app);
    assert(refresh_sensitive);
    on_menu_action(app.menu_refresh, &app);
    assert(loads == old_loads + 1 && reloads == old_reloads && !app.menu_open);
    assert(!strcmp(app.refresh_retry_uri, SITE_URL) && app.load_deadline);
    /* A later explicit main-frame navigation releases the stale retry URI. */
    request_uri = "https://ink.weread.qq.com/other-book";
    navigation_reason = WEBKIT_NAVIGATION_LINK_CLICKED;
    assert(on_navigation(app.view, &sub_frame_value, NULL, &app, NULL, &app));
    assert(app.refresh_retry_uri);
    assert(on_navigation(app.view, &main_frame_value, NULL, &app, NULL, &app));
    assert(!app.refresh_retry_uri);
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

static void write_preference(const char *path, const char *value)
{
    FILE *file = fopen(path, "wb");
    assert(file && fputs(value, file) >= 0 && fclose(file) == 0);
}

static void test_pagepress_preference(const char *directory)
{
    App app = {0};
    char *preference_file = app_path(directory, "/preference");
    app.options.preference_file = preference_file;
    app.preference_request = app_path(preference_file, ".request");
    app.options.awake_file = "/";
    app.options.mapped_input = true;
    app.focused = app.loaded = true;
    app.fsr = (FsrInput *)&test_widgets[10];
    view_uri = frame_uri = SITE_URL;
    reading = true;
    assert(read_pagepress_preference(&app) == PAGEPRESS_PREFERENCE_UNKNOWN);
    write_preference(preference_file, "enabled\n");
    assert(read_pagepress_preference(&app) == PAGEPRESS_PREFERENCE_ENABLED);
    assert(poll_reader(&app) && raw_active && app.whisper_touch_enabled);
    assert(publish_ready(app.preference_request));
    assert(read_pagepress_preference(&app) == PAGEPRESS_PREFERENCE_UNKNOWN);
    assert(poll_reader(&app) && !raw_active && app.whisper_touch_enabled);
    assert(unlink(app.preference_request) == 0);
    write_preference(preference_file, "disabled\n");
    assert(read_pagepress_preference(&app) == PAGEPRESS_PREFERENCE_DISABLED);
    assert(poll_reader(&app) && !raw_active && !app.whisper_touch_enabled);
    KeyEvent key = {0};
    key.keyval = GDK_PAGE_DOWN;
    key.time = 1;
    evaluations = 0;
    assert(!on_key_press(NULL, &key, &app) && evaluations == 0);
    key.time++;
    assert(!on_key_release(NULL, &key, &app));
    write_preference(preference_file, "unknown\n");
    assert(read_pagepress_preference(&app) == PAGEPRESS_PREFERENCE_UNKNOWN);
    key.time++;
    assert(on_key_press(NULL, &key, &app) && evaluations == 1);
    key.time++;
    assert(on_key_release(NULL, &key, &app));
    write_preference(preference_file, "enabled\njunk");
    assert(read_pagepress_preference(&app) == PAGEPRESS_PREFERENCE_UNKNOWN);

    write_preference(preference_file, "enabled\n");
    refresh_preference_after_focus(&app, true);
    assert(access(preference_file, F_OK) != 0);
    assert(access(app.preference_request, F_OK) == 0);
    assert(read_pagepress_preference(&app) == PAGEPRESS_PREFERENCE_UNKNOWN);
    refresh_preference_after_focus(&app, false);
    assert(access(app.preference_request, F_OK) != 0);
    free(preference_file);
    free(app.preference_request);
}

static void test_files(const char *app_dir)
{
    char *source = read_adapter(app_dir);
    assert(source);
    assert(strstr(source, "window.WereadReader.create(document,{originalLayout:true});"));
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
    test_pagepress_preference(directory);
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
    char *preference_run[] = {
        "host", "--run", "--app-dir", "/app", "--cookie-file", "/cookies",
        "--ready-file", "/ready", "--pagepress-preference-file", "/pref", NULL
    };
    memset(&options, 0, sizeof(options));
    assert(parse_options(10, preference_run, &options) && !strcmp(options.preference_file, "/pref"));
    preference_run[9] = "relative";
    memset(&options, 0, sizeof(options));
    assert(!parse_options(10, preference_run, &options));
    char *mode_run[] = {
        "host", "--run", "--app-dir", "/app", "--cookie-file", "/cookies",
        "--ready-file", "/ready", "--mode", "normal",
        "--quick-settings-helper", "/helper", NULL
    };
    memset(&options, 0, sizeof(options));
    assert(parse_options(12, mode_run, &options) && options.mode == RUN_MODE_NORMAL);
    assert(!strcmp(options.quick_settings_helper, "/helper"));
    mode_run[9] = "no-framework";
    memset(&options, 0, sizeof(options));
    assert(parse_options(12, mode_run, &options) && options.mode == RUN_MODE_NO_FRAMEWORK);
    mode_run[11] = "relative";
    memset(&options, 0, sizeof(options));
    assert(!parse_options(12, mode_run, &options));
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
    test_mapping_gate();
    test_reader_diagnostic_codes();
    test_whisper_touch_title();
    test_native_menu();
    test_battery_menu();
    test_menu_geometry();
    test_hotspot();
    test_brightness_geometry();
    test_brightness_panel();
    test_document_failure();
    test_document_ready_before_finish();
    test_refresh_menu();
    test_refresh_origins();
    test_revocation(argv[2], argv[3], argv[4], argv[5]);
    test_files(argv[1]);
    test_options();
    return 0;
}
