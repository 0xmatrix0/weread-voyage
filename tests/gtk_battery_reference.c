/* A naturally sized, unobstructed GTK2 label for framebuffer comparison.
 * The integration container has the GTK2 runtime but no development headers. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef void Widget;
typedef struct { int width, height; } Requisition;
typedef struct { int x, y, width, height; } Allocation;
typedef struct { uint32_t pixel; uint16_t red, green, blue; } Color;

extern int gtk_init_check(int *, char ***);
extern Widget *gtk_window_new(int);
extern void gtk_window_set_title(Widget *, const char *);
extern void gtk_window_set_decorated(Widget *, int);
extern void gtk_window_set_resizable(Widget *, int);
extern Widget *gtk_event_box_new(void);
extern void gtk_event_box_set_visible_window(Widget *, int);
extern Widget *gtk_label_new(const char *);
extern void gtk_label_set_text(Widget *, const char *);
extern void gtk_widget_modify_font(Widget *, void *);
extern void gtk_widget_modify_fg(Widget *, int, const Color *);
extern void gtk_widget_modify_bg(Widget *, int, const Color *);
extern void *pango_font_description_from_string(const char *);
extern void pango_font_description_set_absolute_size(void *, double);
extern void pango_font_description_free(void *);
extern void gtk_container_add(Widget *, Widget *);
extern void gtk_widget_show_all(Widget *);
extern void gtk_widget_size_request(Widget *, Requisition *);
extern void gtk_widget_get_allocation(Widget *, Allocation *);
extern int gtk_events_pending(void);
extern int gtk_main_iteration(void);
extern void gtk_main(void);

int main(int argc, char **argv)
{
    if (argc != 2 || !gtk_init_check(NULL, NULL)) return 1;
    int percent = atoi(argv[1]);
    if (percent < 0 || percent > 100) return 1;
    Widget *window = gtk_window_new(0);
    Widget *box = gtk_event_box_new();
    Widget *label = gtk_label_new("");
    if (!window || !box || !label) return 1;
    char text[48];
    snprintf(text, sizeof(text), "电量 %d%%", percent);
    gtk_window_set_title(window, "Weread battery glyph reference");
    gtk_window_set_decorated(window, 0);
    gtk_window_set_resizable(window, 0);
    gtk_event_box_set_visible_window(box, 1);
    gtk_label_set_text(label, text);
    void *font = pango_font_description_from_string("Sans");
    if (!font) return 1;
    pango_font_description_set_absolute_size(font, 30 * 1024);
    gtk_widget_modify_font(label, font);
    pango_font_description_free(font);
    Color foreground = {0, 85 * 257, 85 * 257, 85 * 257};
    gtk_widget_modify_fg(label, 0, &foreground);
    Color background = {0, 65535, 65535, 65535};
    gtk_widget_modify_bg(box, 0, &background);
    gtk_container_add(box, label);
    gtk_container_add(window, box);
    gtk_widget_show_all(window);
    while (gtk_events_pending()) gtk_main_iteration();

    Requisition request = {0, 0};
    Allocation allocation = {0, 0, 0, 0};
    gtk_widget_size_request(label, &request);
    gtk_widget_get_allocation(label, &allocation);
    printf("%d %d %d %d\n", request.width, request.height,
           allocation.width, allocation.height);
    fflush(stdout);
    gtk_main();
    return 0;
}
