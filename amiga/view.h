#ifndef SR_VIEW_H
#define SR_VIEW_H

struct Screen;
struct Window;
struct TextAttr;
struct TextFont;

enum {
    SOURCE, BROWSE, FORMAT, SCAN, CANCEL, FIND, RX, MODE, CASE, FILTER, APPLY,
    RESET, COPY, EXPORT, ID_PAUSE, ID_LINKS, ID_TEXT, ID_PRESET, ID_SCOPE, ID_UNIQUE,
    ID_SAMPLE, ID_HELP, ID_FIRST, ID_PREV, ID_NEXT, ID_LAST, ID_DETAIL, ID_ORDER,
    ID_COPYALL, ID_SAVEAS, ID_NEW, ROWS, NUM_GADGETS,
    ID_LOAD, ID_SAVE, ID_QUIT, ID_CLEAR, ID_VALUE, ID_MEMBER, ID_BACK, ID_FORWARD,
    ID_HELP1, ID_HELP2, ID_HELP3, ID_HELP4, ID_ABOUT, ID_LISTVIEW,
    ID_COPYFILE, ID_COPYBYTE, ID_FILTERFILE, ID_FILTERHIT, ID_ALL, ID_PICK,
    ID_PATTERN, ID_INPUT = ID_PATTERN+8, ID_TYPE = ID_INPUT+5,
    ID_SORT = ID_TYPE+6, ID_OUT = ID_SORT+4
};

enum { LINKS_MODE, TEXT_MODE, REGEX_MODE };
enum { LIST_VIEW, HELP_VIEW, TOOLS_VIEW, ZOOM_VIEW, OPTIONS_VIEW, PATH_VIEW };

struct Box {
    int x, y, w, h;
};

struct Layout {
    int left, right, head, fields, stride, caption, list, step, lines, detail, bottom;
    int first, selected, kind, page, info, mark;
    int large, wide, compact, glyph, button, edge, foot, nav, end, side, gap;
    int layer, help, output, example, choice, has_file, touched, drop, option, cursor;
    const char *path_title, *confirm;
    struct Box box[NUM_GADGETS];
};

extern struct Layout ui;
extern const char *sr_patterns[][2];
extern const char *sort_labels[], *save_labels[];

int view_open(struct Window *win, struct TextAttr *font, const char *cpu, int owner);
struct StringExtend;
void view_field(struct StringExtend *ext);
void view_close(void);
void view_clip_close(void);
void view_refresh(void);
void view_start(void);
void view_tick(void);
void view_results(void);
void view_choice(int previous);
void view_scroll(void);
void view_tools(void);
int view_enabled(int id);
void view_more(int move);
int view_hit(int x, int y);
int view_options(int id);
void view_message(const char *text);
int view_copy(const char *text);

#endif
