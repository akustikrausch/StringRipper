#include <stdio.h>
#include <string.h>
#include <ctype.h>
#ifdef SR_WARPOS
#include <stdarg.h>
#define __REG__(r,p) p
#pragma amiga-align
#endif
#include <exec/exec.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/sghooks.h>
#include <intuition/gadgetclass.h>
#include <libraries/gadtools.h>
#include <libraries/asl.h>
#include <workbench/startup.h>
#include <rexx/storage.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/gadtools.h>
#include <proto/asl.h>
#include <proto/rexxsyslib.h>
#include <clib/alib_protos.h>
#ifdef SR_WARPOS
#pragma default-align
typedef char check_amiga_layout[sizeof(struct Node) == 14 &&
                              sizeof(struct Message) == 20 &&
                              sizeof(struct NewGadget) == 30 ? 1 : -1];
#endif
#include "version.h"
#include "sr.h"
#include "view.h"
#ifdef SR_CLASSIC
#include <workbench/workbench.h>
#include <proto/wb.h>
#endif
#ifdef SR_WARPOS
#include "warp.h"
#endif

#ifdef __amigaos4__
struct Library *GadToolsBase, *AslBase;
struct Library *IntuitionBase, *RexxSysBase;
struct IntuitionIFace *IIntuition;
struct GadToolsIFace *IGadTools;
struct AslIFace *IAsl;
struct RexxSysIFace *IRexxSys;
static struct WBStartup *WBenchMsg;
#define CHECKREXXMSG(m) IsRexxMsg(m)
#define SR_PLATFORM " (AmigaOS 4 PowerPC)"
#else
struct IntuitionBase *IntuitionBase;
struct Library *GadToolsBase, *AslBase;
struct RxsLib *RexxSysBase;
extern struct WBStartup *WBenchMsg;
#ifdef SR_WARPOS
#define SR_PLATFORM " (WarpOS PowerPC)"
static void warp_attrs(struct Gadget *g, struct Window *w, struct Requester *req, ...)
{
    va_list tags;
    va_start(tags, req);
    GT_SetGadgetAttrsA(g, w, req, (const struct TagItem *)tags);
    va_end(tags);
}
#define GT_SetGadgetAttrs warp_attrs
#else
#define SR_PLATFORM ""
#endif
#endif

static char version[] = "$VER: StringRipper " SR_VER_STR SR_PLATFORM;
static char *modes[] = {"ASCII", "PETSCII", "SHIFTED", "UTF16LE", "UTF16BE", NULL};
enum { NUM_MODES = sizeof modes / sizeof modes[0] - 1 };
static const char *names[] = {"AUTO","RAW","ZIP","LHA","ADF","DMS"};
const char *sort_labels[] = {"Input","Value","File","Offset"};
const char *save_labels[] = {"TSV","TXT","CSV","JSON"};
static const char *outputs[] = {"EXPORT","EXPORTTXT","EXPORTCSV","EXPORTJSON"};
const char *sr_patterns[][2] = {
    {"Words", "[A-Za-z]{4,}"},
    {"Numbers", "[0-9]+"},
    {"Dates", "[0-9]{4}-[0-9]{2}-[0-9]{2}"},
    {"Times", "[0-9]{2}:[0-9]{2}"},
    {"File names", "[A-Za-z0-9_-]+[.][A-Za-z]{2,4}"},
    {"Text lines", ".{4,}"},
    {"Labels", "[A-Za-z]+-[0-9]+"},
    {"Example flowers", "(Rose|Leaf)-[0-9]+"}
};
static int closing, dialog;
static struct Menu *menu;
static char typed[SR_TEXT+1];
static struct Window *win;
static struct MsgPort *port;
static struct Gadget *first, *gad[NUM_GADGETS];
static struct FileRequester *open_req, *save_req;
static APTR visual;
static char reply[320];

static int batch(int argc, char **argv)
{
    int i, rc, result = 0;
    if (argc < 3) {
        puts("usage: StringRipper --batch \"FIND text\" \"SCAN file\" \"EXPORT newfile\"");
        return 10;
    }
    for (i = 2; i < argc; ++i) {
        rc = sr_command(argv[i], reply, sizeof reply);
        if (!rc && sr_busy()) {
            while (sr_busy()) {
#ifdef SR_WARPOS
                ULONG signal = sr_poll(0);
#else
                ULONG signal = SetSignal(0, SIGBREAKF_CTRL_C);
#endif
                if (signal & SIGBREAKF_CTRL_C) {
                    sr_command("CANCEL", reply, sizeof reply);
                    puts(reply);
                    return 5;
                }
#ifndef SR_WARPOS
                sr_step();
#endif
            }
            puts(sr_status());
            rc = sr_code();
        } else puts(sr_answer(reply));
        sr_replied();
        if (rc >= 10) return rc;
        if (rc > result) result = rc;
    }
    return result;
}

static void message(const char *text)
{
    view_message(text);
}

static int scroll_unit = 1;

static int scaled(int n)
{
    return (n+scroll_unit-1)/scroll_unit;
}

static int bar_top(void)
{
    int max = sr_count()-ui.lines;
    return ui.first >= max && max > 0 ? scaled(max) : ui.first/scroll_unit;
}

static void scroll(int top)
{
    int max = sr_count() - ui.lines;
    if (top > max) top = max;
    if (top < 0) top = 0;
    if (top == ui.first) return;
    ui.first = top;
    view_scroll();
}

static void choose(int index)
{
    int old = ui.selected, firstrow = ui.first;
    if (index < 0 || index >= sr_count() || sr_busy()) return;
    if (index != old) {
        ui.info = 0;
        ui.page = -1;
        ui.mark = sr_mark(index);
    }
    ui.selected = index;
    if (index < ui.first) scroll(index);
    if (index >= ui.first + ui.lines) scroll(index - ui.lines + 1);
    if (firstrow != ui.first) {
        GT_SetGadgetAttrs(gad[ROWS], win, NULL, GTSC_Top, bar_top(), TAG_DONE);
        old = index;
    }
    view_choice(old);
}

static void refresh_rows(const char *keep)
{
    int i, n = sr_busy() ? 0 : sr_count();
    ui.first = 0;
    ui.selected = n ? 0 : -1;
    ui.info = 0;
    ui.page = -1;
    if (keep && n) {
        for (i = 0; i < n; ++i) {
            if (sr_row(i) != keep && (!sr_unique() || strcmp(sr_row(i), keep))) continue;
            ui.selected = i;
            if (i >= ui.lines) ui.first = i - ui.lines + 1;
            break;
        }
    }
    ui.mark = sr_mark(ui.selected);
    scroll_unit = 1;
    while ((n > ui.lines ? scaled(n-ui.lines) : 0)+scaled(ui.lines) > 32760)
        scroll_unit <<= 1;
    GT_SetGadgetAttrs(gad[ROWS], win, NULL,
                      GTSC_Total, (n > ui.lines ? scaled(n-ui.lines) : 0)+scaled(ui.lines),
                      GTSC_Visible, scaled(ui.lines), GTSC_Top, bar_top(),
                      GA_Disabled, n <= ui.lines, TAG_DONE);
    view_results();
}

static void enable_tools(void)
{
    int i;
#ifdef SR_WARPOS
    if (UtilityBase) {
        static struct Hook hook = {{0}, sr_buttons, NULL, NULL};
        struct Buttons buttons = {GadToolsBase, win, gad, gad[CANCEL], EXPORT+1, sr_busy()};
        CallHookPkt(&hook, NULL, &buttons);
    } else
#endif
    {
        for (i = SOURCE; i < ROWS; ++i) {
            int off = !view_enabled(i);
            if (gad[i] && off != !!(gad[i]->Flags & GFLG_DISABLED))
                GT_SetGadgetAttrs(gad[i], win, NULL, GA_Disabled, off, TAG_DONE);
        }
    }
    view_tools();
}

static void controls(void)
{
    refresh_rows(NULL);
    enable_tools();
}

static int current_mode(void)
{
    int n = 0;
    while (modes[n] && strcmp(modes[n], sr_mode())) ++n;
    return modes[n] ? n : 0;
}

static void set_string(int id, const char *s)
{
    GT_SetGadgetAttrs(gad[id], win, NULL, GTST_String, s, TAG_DONE);
    if (id == SOURCE) ui.has_file = *s != 0;
}

static const char *value(int id)
{
    return (char *)((struct StringInfo *)gad[id]->SpecialInfo)->Buffer;
}

static int command(const char *line)
{
    int running = sr_busy(), rc;
    const char *keep = ui.selected < 0 ? NULL : sr_row(ui.selected);
    char verb[12];
    unsigned i = 0;
    while (*line == ' ') ++line;
    while (i < sizeof verb - 1 && line[i] && line[i] != ' ' && line[i] != '\t') {
        verb[i] = toupper((unsigned char)line[i]);
        ++i;
    }
    verb[i] = 0;
    rc = sr_window_command(line, reply, sizeof reply);
    if (!strcmp(verb, "STATUS") || !strcmp(verb, "GET") || !strcmp(verb, "COUNT") ||
        !strcmp(verb, "INFO") || !strcmp(verb, "PART") ||
        !strcmp(verb, "MEMBER") || !strcmp(verb, "CURRENT") || !strcmp(verb, "MEMORY")) return rc;
    if (!strcmp(verb, "SCAN") || !strcmp(verb, "DEMO")) {
        if (!rc || (!running && !strcmp(reply, sr_status()))) {
            set_string(SOURCE, sr_path());
            ui.example = !strcmp(verb, "DEMO");
            view_start();
            controls();
        } else message(reply);
        return rc;
    }
    if (rc) { message(reply); return rc; }
    if (!strcmp(verb, "FILTER") || !strcmp(verb, "SCOPE") || !strcmp(verb, "UNIQUE") ||
        !strcmp(verb, "ORDER")) {
        if (!strcmp(verb, "FILTER")) set_string(FILTER, sr_filter());
        ui.layer = LIST_VIEW;
        refresh_rows(keep);
        enable_tools();
        return 0;
    }
    if (!strcmp(verb, "FIND") || !strcmp(verb, "REGEX") || !strcmp(verb, "LOADPRESET")) {
        set_string(FIND, sr_find());
        ui.kind = sr_regex() ? REGEX_MODE : *sr_find() ? TEXT_MODE : LINKS_MODE;
        if (*sr_find()) strcpy(typed, sr_find());
        view_tools();
    }
    if (!*sr_path() && (!strcmp(verb, "FIND") || !strcmp(verb, "REGEX") ||
        !strcmp(verb, "LOADPRESET"))) view_results();
    if (!strcmp(verb, "CASE") || !strcmp(verb, "MODE") || !strcmp(verb, "ARCHIVE"))
        view_tools();
    if (!strcmp(verb, "CLEAR")) {
        view_start();
        controls();
    } else if (running != sr_busy()) controls();
    else if (!strcmp(verb, "PAUSE") || !strcmp(verb, "RESUME")) {
        view_tools();
        view_choice(ui.selected);
    } else message(reply);
    return 0;
}

static int field(const char *name, const char *text)
{
    char line[SR_PATH + 20];
    snprintf(line, sizeof line, "%s \"%s\"", name, text);
    return command(line);
}

#ifdef __amigaos4__
static void *open_interface(struct Library **base, const char *name)
{
    *base = OpenLibrary(name, 0);
    return *base ? GetInterface(*base, "main", 1, NULL) : NULL;
}

static void close_interface(struct Library *base, void *iface)
{
    if (iface) DropInterface((struct Interface *)iface);
    if (base) CloseLibrary(base);
}
#define free_port(p) FreeSysObject(ASOT_PORT, p)
#else
#define free_port(p) DeleteMsgPort(p)
#endif

static struct FileRequester *file_panel(int save)
{
    struct FileRequester **p = save ? &save_req : &open_req;
    if (*p) return *p;
#ifdef __amigaos4__
    if (!AslBase) IAsl = open_interface(&AslBase, "asl.library");
    if (!IAsl) return NULL;
#else
    if (!AslBase) AslBase = OpenLibrary((STRPTR)"asl.library", 37);
    if (!AslBase) return NULL;
#endif
    *p = AllocAslRequestTags(ASL_FileRequest, ASLFR_TitleText,
             save ? "Export to a new file" : "Open local file",
             ASLFR_Flags1, save ? FRF_DOSAVEMODE : 0, TAG_DONE);
    return *p;
}

static struct TextAttr font = {(STRPTR)"topaz.font", 8, FS_NORMAL, FPF_ROMFONT};

static const char *dialog_name(void)
{
    static const char *labels[] = {
        "Export hits as TSV", "Export values as TXT",
        "Export hits as CSV", "Export hits as JSON"
    };
    if (dialog == ID_SAVE) return "Save a new search preset";
    if (dialog == ID_LOAD) return "Load search preset";
    if (dialog == EXPORT) return labels[ui.output];
    return "Open local file";
}

static const char *suggestion(void)
{
    static const char *names[] = {"Matches.tsv","Matches.txt","Matches.csv","Matches.json"};
    return dialog == ID_SAVE ? "Search.srp" : dialog == EXPORT ? names[ui.output] : "";
}

static void submit_path(const char *path)
{
    if (dialog == ID_SAVE || dialog == EXPORT) {
        if (field(dialog == ID_SAVE ? "SAVEPRESET" : outputs[ui.output], path))
            message("Cannot save. Choose a new name");
        else message(dialog == ID_SAVE ? "Search preset saved" : "Visible results saved");
    } else if (dialog == ID_LOAD) field("LOADPRESET", path);
    else {
        set_string(SOURCE, path);
        ui.example = 0;
        if (!*sr_path()) view_scroll();
        message("Choose a search and press Scan");
    }
}
#ifdef SR_CLASSIC
static void rexx(int closing);
static void path_entry(int save);
#include "picker.h"
#endif

static void select_path(int save)
{
    char path[SR_PATH + 1];
    struct FileRequester *req = file_panel(save);
    if (!req) {
#ifdef SR_CLASSIC
        compact_request(save);
#else
        message("File requester unavailable");
#endif
        return;
    }
    if (!AslRequestTags(req, ASLFR_Window, win, ASLFR_TitleText, dialog_name(),
                        ASLFR_InitialFile, suggestion(), ASLFR_PrivateIDCMP, TRUE,
                        ASLFR_SleepWindow, TRUE, TAG_DONE)) return;
    if (!*req->fr_File) return;
    if (strlen((char *)req->fr_Drawer) > SR_PATH) {
        message("Path too long");
        return;
    }
    strcpy(path, (char *)req->fr_Drawer);
    if (!AddPart((STRPTR)path, req->fr_File, sizeof path)) message("Path too long");
    else submit_path(path);
}

static void free_panels(void)
{
    if (save_req) FreeAslRequest(save_req);
    if (open_req) FreeAslRequest(open_req);
    save_req = open_req = NULL;
}

static void request(int id)
{
    int save = id == EXPORT || id == ID_SAVE;
    dialog = id;
#ifdef SR_CLASSIC
    if (AvailMem(MEMF_PUBLIC) < 155648) {
        compact_request(save);
        return;
    }
#endif
    select_path(save);
#ifdef SR_CLASSIC
    if (AslBase && AvailMem(MEMF_PUBLIC) < 131072) {
        free_panels();
        CloseLibrary(AslBase);
        AslBase = NULL;
    }
#endif
}

static void layer(int target)
{
    ui.layer = target;
    ui.page = -1;
    GT_SetGadgetAttrs(gad[ROWS], win, NULL, GA_Disabled,
                      target != LIST_VIEW || sr_count() <= ui.lines, TAG_DONE);
    enable_tools();
    view_results();
}

static char previous_source[SR_PATH+1];

#ifdef SR_CLASSIC
static void path_entry(int save)
{
    strcpy(previous_source, value(SOURCE));
    set_string(SOURCE, suggestion());
    ui.path_title = dialog_name();
    ui.confirm = save ? "Save" : "Open";
    layer(PATH_VIEW);
    ActivateGadget(gad[SOURCE], win, NULL);
}
#endif

static void finish_path(int confirm)
{
    char path[SR_PATH+1];
    if (confirm && !*value(SOURCE)) {
        message("Enter a path in File");
        ActivateGadget(gad[SOURCE], win, NULL);
        return;
    }
    strcpy(path, value(SOURCE));
    set_string(SOURCE, previous_source);
    layer(LIST_VIEW);
    if (confirm) submit_path(path);
    else message("Cancelled");
}

static void kind(int target)
{
    if (ui.layer) layer(LIST_VIEW);
    if (target == LINKS_MODE) {
        if (*value(FIND)) strcpy(typed, value(FIND));
        set_string(FIND, "");
    } else if (ui.kind == LINKS_MODE && !*value(FIND)) set_string(FIND, typed);
    ui.kind = target;
    view_tools();
    if (!*sr_path()) view_results();
    if (target == LINKS_MODE) message("Find links in the selected file");
    else {
        message(target == REGEX_MODE ? "Type a pattern or choose Presets" : "Enter text to find");
        ActivateGadget(gad[FIND], win, NULL);
    }
}

static int query(void)
{
    const char *s = value(FIND);
    if (!*s && ui.kind != LINKS_MODE) {
        message(ui.kind == TEXT_MODE ? "Enter text or choose Links" : "Enter a pattern or try Presets");
        ActivateGadget(gad[FIND], win, NULL);
        return 0;
    }
    if ((ui.kind == REGEX_MODE) != sr_regex() || strcmp(s, sr_find())) {
        if (field(ui.kind == REGEX_MODE ? "REGEX" : "FIND", s)) {
            ActivateGadget(gad[FIND], win, NULL);
            return 0;
        }
    }
    return 1;
}

static void begin(void)
{
    char display[SR_TEXT+1];
    int rc;
    if (!*value(SOURCE)) {
        message("Browse for a file or try Example");
        ActivateGadget(gad[SOURCE], win, NULL);
        return;
    }
    if (!query()) return;
    strcpy(display, value(FILTER));
    if (ui.example && !strcmp(value(SOURCE), "<Example>")) rc = command("DEMO");
    else rc = field("SCAN", value(SOURCE));
    if (!rc && strcmp(display, sr_filter())) field("FILTER", display);
}

static void new_search(int sample)
{
    static const char *reset[] = {"CLEAR","FIND","CASE OFF","MODE ASCII",
                                   "ARCHIVE AUTO","FILTER","SCOPE VALUE",NULL};
    int i;
    for (i = 0; reset[i]; ++i) sr_window_command(reset[i], reply, sizeof reply);
    *typed = 0;
    ui.example = sample;
    ui.kind = LINKS_MODE;
    ui.output = ui.info = 0;
    set_string(FIND, "");
    set_string(FILTER, "");
    set_string(SOURCE, sample ? "<Example>" : "");
    if (sample) {
        sr_window_command("DEMO", reply, sizeof reply);
#ifndef SR_WARPOS
        while (sr_busy()) sr_step();
#endif
    }
    view_start();
    controls();
    if (sample && !sr_code() && !sr_busy()) message("Try Unique or filter for park");
}

static void options(int id)
{
    int i;
    if (ui.layer == OPTIONS_VIEW && ui.option == id) { layer(LIST_VIEW); return; }
    ui.option = id;
    if (id == FORMAT) {
        for (i = 0; i < 6 && strcmp(names[i], sr_format()); ++i) {}
        ui.cursor = i == 6 ? 0 : i;
    } else if (id == ID_SCOPE) ui.cursor = sr_scope();
    else if (id == MODE) ui.cursor = current_mode();
    else if (id == ID_ORDER) ui.cursor = sr_order();
    else ui.cursor = ui.output;
    layer(OPTIONS_VIEW);
}

static void select_option(void)
{
    int i = ui.cursor;
    layer(LIST_VIEW);
    switch (ui.option) {
    case FORMAT: field("ARCHIVE", names[i]); break;
    case MODE: field("MODE", modes[i]); break;
    case ID_SCOPE: field("SCOPE", i ? "FILE" : "VALUE"); break;
    case ID_ORDER: field("ORDER", sort_labels[i]); break;
    default:
        ui.output = i;
        view_tools();
        if (ui.option == EXPORT) request(EXPORT);
        else message("Format ready. Choose Export");
        break;
    }
}

static void use_filter(int id)
{
    const char *keep = ui.selected < 0 ? NULL : sr_row(ui.selected);
    int file = id == ID_FILTERFILE;
    const char *to = id == ID_ALL ? "" : file ? sr_origin(ui.selected) : keep;
    char line[SR_TEXT+12];
    if (!to || strlen(to) > SR_TEXT) { message("Filter limit is 127 bytes"); return; }
    if (id == ID_ALL) {
        sr_window_command("UNIQUE OFF", reply, sizeof reply);
        sr_window_command("ORDER INPUT", reply, sizeof reply);
    }
    snprintf(line, sizeof line, "FILTER \"%s\"", to);
    sr_window_command(file ? "SCOPE FILE" : "SCOPE VALUE", reply, sizeof reply);
    sr_window_command(line, reply, sizeof reply);
    set_string(FILTER, sr_filter());
    ui.layer = LIST_VIEW;
    refresh_rows(keep);
    enable_tools();
}

static void action(int id, int code)
{
    char s[44];
    int i;
    if (id < 0 || !view_enabled(id)) return;
    if (code == 0x09 && (id == SOURCE || id == FIND || id == FILTER)) return;
    if (ui.layer == PATH_VIEW && id != ID_QUIT) {
        finish_path(id == SOURCE || id == ID_PICK);
        return;
    }
    if (id >= ID_HELP1 && id <= ID_ABOUT) {
        ui.help = id-ID_HELP1;
        layer(HELP_VIEW);
        return;
    }
    if (id >= ID_PATTERN && id < ID_INPUT) {
        ui.choice = id-ID_PATTERN;
        if (ui.layer) layer(LIST_VIEW);
        set_string(FIND, sr_patterns[ui.choice][1]);
        ui.kind = REGEX_MODE;
        view_tools();
        if (!*sr_path()) view_results();
        message("Pattern ready. Press Scan");
        return;
    }
    if (id >= ID_INPUT && id < ID_TYPE) { field("MODE", modes[id-ID_INPUT]); return; }
    if (id >= ID_TYPE && id < ID_SORT) { field("ARCHIVE", names[id-ID_TYPE]); return; }
    if (id >= ID_SORT && id < ID_OUT) { field("ORDER", sort_labels[id-ID_SORT]); return; }
    if (id >= ID_OUT && id < ID_OUT+4) {
        ui.output = id-ID_OUT;
        view_tools();
        if (sr_count()) request(EXPORT);
        else message("Scan a file before exporting");
        return;
    }
    if (ui.layer && (id == BROWSE || id == SCAN || id == FIND || id == SOURCE ||
                     id == ID_LOAD || id == ID_SAVE)) layer(LIST_VIEW);
    switch (id) {
    case ID_HELP:
        if (ui.layer) layer(LIST_VIEW);
        else {
            ui.help = 0;
            layer(HELP_VIEW);
        }
        break;
    case ID_LISTVIEW: layer(LIST_VIEW); break;
    case ID_LOAD:
    case BROWSE: request(id); break;
    case ID_SAVE: if (query()) request(id); break;
    case ID_NEW: new_search(0); break;
    case ID_PICK: select_option(); break;
    case ID_COPYFILE:
        message(view_copy(sr_origin(ui.selected)) ? "Copied file" : "Cannot write clipboard");
        break;
    case ID_COPYBYTE:
        snprintf(s, sizeof s, "%lu", sr_offset(ui.selected));
        message(view_copy(s) ? "Copied offset" : "Cannot write clipboard");
        break;
    case ID_FILTERHIT:
    case ID_FILTERFILE:
    case ID_ALL: use_filter(id); break;
    case ID_CLEAR: command("CLEAR"); break;
    case ID_SAMPLE: new_search(1); break;
    case ID_LINKS: kind(LINKS_MODE); break;
    case ID_TEXT: kind(TEXT_MODE); break;
    case RX: kind(REGEX_MODE); break;
    case ID_PRESET: layer(ui.layer == TOOLS_VIEW ? LIST_VIEW : TOOLS_VIEW); break;
    case SOURCE:
    case FIND:
    case SCAN: begin(); break;
    case ID_PAUSE: command(sr_paused() ? "RESUME" : "PAUSE"); break;
    case CANCEL: command("CANCEL"); break;
    case FORMAT:
        for (i = 0; i < 6 && strcmp(names[i], sr_format()); ++i) {}
        field("ARCHIVE", names[(i+1)%6]);
        break;
    case MODE: field("MODE", modes[(current_mode()+1)%NUM_MODES]); break;
    case CASE: command(sr_case() ? "CASE OFF" : "CASE ON"); break;
    case ID_SCOPE: command(sr_scope() ? "SCOPE VALUE" : "SCOPE FILE"); break;
    case ID_UNIQUE: command(sr_unique() ? "UNIQUE OFF" : "UNIQUE ON"); break;
    case ID_ORDER: field("ORDER", sort_labels[(sr_order()+1)%4]); break;
    case FILTER:
    case APPLY: field("FILTER", value(FILTER)); break;
    case RESET: command("FILTER"); break;
    case ID_COPYALL:
    case COPY:
        message(view_copy(id == COPY ? sr_row(ui.selected) : NULL) ?
                (id == COPY ? "Copied" : "Copied visible values") : "Cannot write clipboard");
        break;
    case ID_SAVEAS:
        ui.output = (ui.output+1)%4;
        snprintf(s, sizeof s, "Export as %s", save_labels[ui.output]);
        message(s);
        break;
    case EXPORT: request(EXPORT); break;
    case ID_FIRST: choose(0); break;
    case ID_PREV: choose(ui.selected-1); break;
    case ID_NEXT: choose(ui.selected+1); break;
    case ID_LAST: choose(sr_count()-1); break;
    case ID_DETAIL: layer(ui.layer == ZOOM_VIEW ? LIST_VIEW : ZOOM_VIEW); break;
    case ID_MEMBER: view_more(0); break;
    case ID_BACK: view_more(code ? -2 : -1); break;
    case ID_FORWARD: view_more(code ? 2 : 1); break;
    case ROWS: if (!ui.layer) scroll(code*scroll_unit); break;
    case ID_QUIT: closing = 1; break;
    }
}

static void gadget(int id, int code)
{
    if (!view_enabled(id)) return;
    if (id == MODE || id == FORMAT || id == ID_ORDER || id == ID_SCOPE ||
        id == ID_SAVEAS || id == EXPORT) options(id);
    else action(id, code);
}

static void key(int code)
{
    if (ui.layer == PATH_VIEW) {
        if (code == 27 || code == 13) finish_path(code == 13);
        return;
    }
    if (code == 27) {
        if (sr_busy()) action(CANCEL, 0);
        else if (ui.layer) layer(LIST_VIEW);
        return;
    }
    if (code == ' ') { action(ID_PAUSE, 0); return; }
    if (sr_busy()) return;
    if (ui.layer == OPTIONS_VIEW && (code == 13 ||
        (code >= '1' && code < '1'+view_options(ui.option)))) {
        if (code != 13) ui.cursor = code-'1';
        select_option();
        return;
    }
    if (ui.layer == TOOLS_VIEW && code >= '1' && code <= '8') {
        action(ID_PATTERN+code-'1', 0);
        return;
    }
    switch (toupper(code)) {
    case 13:
        if (ui.layer == TOOLS_VIEW) action(ID_PATTERN+ui.choice, 0);
        else if (ui.layer == HELP_VIEW) layer(LIST_VIEW);
        else action(ID_DETAIL, 0);
        break;
    case 'P': ActivateGadget(gad[SOURCE], win, NULL); break;
    case 'B': action(BROWSE, 0); break;
    case 'S': action(SCAN, 0); break;
    case 'F': action(ID_TEXT, 0); break;
    case 'L': case 6: ActivateGadget(gad[FILTER], win, NULL); break;
    case 'A': action(APPLY, 0); break;
    case 'R': action(RESET, 0); break;
    case 'Y': case 3: action(COPY, 0); break;
    case 'E': action(EXPORT, 0); break;
    case 'C': action(CASE, 0); break;
    case 'U': action(ID_LINKS, 0); break;
    case 'X': action(ui.kind == REGEX_MODE ? (*value(FIND) ? ID_TEXT : ID_LINKS) : RX, 0); break;
    case 'T': action(FORMAT, 0); break;
    case 'I': action(ID_MEMBER, 0); break;
    case 'D': action(ID_SAMPLE, 0); break;
    case 'H': action(ID_HELP, 0); break;
    case 'G': action(ID_UNIQUE, 0); break;
    case 'O': action(ID_ORDER, 0); break;
    case 'K': action(ID_PRESET, 0); break;
    case '<': case '>': view_more(code == '<' ? -2 : 2); break;
    case '[': case ',': view_more(-1); break;
    case ']': case '.': view_more(1); break;
    case 'M': action(MODE, 0); break;
    }
}

#define TITLE(t) { NM_TITLE, (STRPTR)t, NULL, 0, 0, NULL }
#define ITEM(t,id) { NM_ITEM, (STRPTR)t, NULL, 0, 0, (APTR)(id) }
#define SUB(t,id) { NM_SUB, (STRPTR)t, NULL, 0, 0, (APTR)(id) }
static struct NewMenu actions[] = {
    TITLE("File"),
    ITEM("New search", ID_NEW),
    ITEM("Open file...    B", BROWSE),
    ITEM("Try example     D", ID_SAMPLE),
    ITEM(NM_BARLABEL, 0),
    ITEM("Load preset...", ID_LOAD),
    ITEM("Save preset...", ID_SAVE),
    ITEM(NM_BARLABEL, 0),
    ITEM("Quit", ID_QUIT),
    TITLE("Search"),
    ITEM("Find links       U", ID_LINKS),
    ITEM("Find text        F", ID_TEXT),
    ITEM("Regex            X", RX),
    ITEM("Presets          K", ID_PRESET),
    ITEM("Match case       C", CASE),
    ITEM("Input type", 0),
    SUB("Auto", ID_TYPE), SUB("Raw", ID_TYPE+1), SUB("ZIP", ID_TYPE+2),
    SUB("LhA", ID_TYPE+3), SUB("ADF", ID_TYPE+4), SUB("DMS", ID_TYPE+5),
    ITEM("Encoding", 0),
    SUB("ASCII", ID_INPUT), SUB("PETSCII", ID_INPUT+1), SUB("Shifted", ID_INPUT+2),
    SUB("UTF-16 LE", ID_INPUT+3), SUB("UTF-16 BE", ID_INPUT+4),
    ITEM(NM_BARLABEL, 0),
    ITEM("Scan             S", SCAN),
    ITEM("Pause / resume   Space", ID_PAUSE),
    ITEM("Stop             Esc", CANCEL),
    TITLE("Results"),
    ITEM("Show details    Return", ID_DETAIL),
    ITEM("Value / file    I", ID_MEMBER),
    ITEM("Previous page   [", ID_BACK),
    ITEM("Next page       ]", ID_FORWARD),
    ITEM("Jump to", 0),
    SUB("First row", ID_FIRST), SUB("Previous row", ID_PREV),
    SUB("Next row", ID_NEXT), SUB("Last row", ID_LAST),
    ITEM(NM_BARLABEL, 0),
    ITEM("Selection", 0),
    SUB("Copy file", ID_COPYFILE), SUB("Copy byte offset", ID_COPYBYTE),
    SUB("Filter this value", ID_FILTERHIT), SUB("Filter this file", ID_FILTERFILE),
    SUB("Restore all hits", ID_ALL),
    ITEM("Filter by value / file", ID_SCOPE),
    ITEM("Apply filter    A", APPLY),
    ITEM("Clear filter    R", RESET),
    ITEM("Unique values   G", ID_UNIQUE),
    ITEM("Order by", 0),
    SUB("Input", ID_SORT), SUB("Value", ID_SORT+1),
    SUB("File", ID_SORT+2), SUB("Byte offset", ID_SORT+3),
    ITEM("Clear results", ID_CLEAR),
    TITLE("Export"),
    ITEM("Copy value     Y", COPY),
    ITEM("Copy all visible", ID_COPYALL),
    ITEM(NM_BARLABEL, 0),
    ITEM("TSV with offsets...", ID_OUT),
    ITEM("Text values...", ID_OUT+1),
    ITEM("CSV table...", ID_OUT+2),
    ITEM("JSON records...", ID_OUT+3),
    TITLE("Help"),
    ITEM("First steps     H", ID_HELP1),
    ITEM("Search options", ID_HELP2),
    ITEM("Results", ID_HELP3),
    ITEM("Keyboard", ID_HELP4),
    ITEM("About", ID_ABOUT),
    {NM_END, NULL, NULL, 0, 0, NULL}
};

static void pick_menu(UWORD code)
{
    while (code != MENUNULL) {
        struct MenuItem *item = ItemAddress(menu, code);
        int id;
        if (!item) break;
        id = (int)GTMENUITEM_USERDATA(item);
        code = item->NextSelect;
        if (id) action(id, 0);
        if (closing) break;
    }
    view_tools();
}

static void click(int x, int y, int shift, ULONG sec, ULONG micro)
{
    static int previous = -1;
    static ULONG secs, micros;
    int id, row;
    if (sr_busy()) return;
    id = view_hit(x, y);
    if (id >= 0) { action(id, shift); return; }
    if (ui.layer || x < ui.left || x >= ui.edge-18 || y < ui.list ||
        y >= ui.list + ui.lines*ui.step) return;
    row = ui.first+(y-ui.list)/ui.step;
    if (row >= sr_count()) return;
    if (previous == row && ui.selected == row && DoubleClick(secs, micros, sec, micro)) {
        previous = -1;
        layer(ZOOM_VIEW);
    } else {
        choose(row);
        previous = row;
        secs = sec;
        micros = micro;
    }
}

static void arrows(int code, int shift)
{
    int i;
    if (ui.layer == PATH_VIEW || sr_busy() || code < 0x4c || code > 0x4f) return;
    if (ui.layer == OPTIONS_VIEW) {
        int n = view_options(ui.option);
        i = code == 0x4c ? -2 : code == 0x4d ? 2 : code == 0x4e ? 1 : -1;
        ui.cursor = (ui.cursor+n+i)%n;
        view_choice(ui.selected);
        return;
    }
    if (ui.layer == TOOLS_VIEW) {
        i = code == 0x4c ? -2 : code == 0x4d ? 2 : code == 0x4e ? 1 : -1;
        ui.choice = (ui.choice+i+8)%8;
        view_choice(ui.selected);
        return;
    }
    if (ui.layer == HELP_VIEW) {
        ui.help = (ui.help+(code == 0x4c || code == 0x4f ? 4 : 1))%5;
        view_choice(ui.selected);
        return;
    }
    if (code == 0x4c) choose(shift ? 0 : ui.selected-1);
    if (code == 0x4d) choose(shift ? sr_count()-1 : ui.selected+1);
    if (code == 0x4f || code == 0x4e) {
        if (shift || ui.layer == ZOOM_VIEW) view_more((code == 0x4f ? -1 : 1)*(shift ? 2 : 1));
        else if (code == 0x4f) choose(ui.selected < ui.lines ? 0 : ui.selected-ui.lines);
        else choose(ui.selected+ui.lines >= sr_count() ? sr_count()-1 : ui.selected+ui.lines);
    }
}

static void open_port(void)
{
    int taken;
#ifdef __amigaos4__
    IRexxSys = open_interface(&RexxSysBase, "rexxsyslib.library");
    if (!IRexxSys || !(port = AllocSysObject(ASOT_PORT, NULL))) return;
#else
    RexxSysBase = (struct RxsLib *)OpenLibrary((STRPTR)"rexxsyslib.library", 0);
    if (!RexxSysBase || !(port = CreateMsgPort())) return;
#endif
    port->mp_Node.ln_Name = (STRPTR)"STRINGRIPPER";
    Forbid();
    taken = FindPort(port->mp_Node.ln_Name) != NULL;
    if (!taken) AddPort(port);
    Permit();
    if (taken) {
        free_port(port);
        port = NULL;
    }
}

static void rexx(int closing)
{
    struct Message *m;
    struct RexxMsg *rx;
    int budget = 8;
    while ((m = GetMsg(port))) {
        rx = (struct RexxMsg *)m;
        if (m->mn_Length >= sizeof *rx && CHECKREXXMSG(rx)) {
            rx->rm_Result1 = 10;
            rx->rm_Result2 = 0;
            if (!closing && (rx->rm_Action & RXCODEMASK) == RXCOMM && ARG0(rx) &&
                (size_t)LengthArgstring(ARG0(rx)) == strlen((char *)ARG0(rx))) {
                rx->rm_Result1 = command((char *)ARG0(rx));
                if (!rx->rm_Result1 && (rx->rm_Action & RXFF_RESULT)) {
                    const char *answer = sr_answer(reply);
                    size_t size = strlen(answer);
                    if (size <= 65535) rx->rm_Result2 = (LONG)CreateArgstring((STRPTR)answer, size);
                    if (!rx->rm_Result2) rx->rm_Result1 = 10;
                }
                sr_replied();
            }
        }
        ReplyMsg(m);
        if (!closing && !--budget) {
            Signal(port->mp_SigTask, 1UL << port->mp_SigBit);
            break;
        }
    }
}

#ifdef SR_CLASSIC
struct Library *WorkbenchBase;
static struct MsgPort *inbox;
static struct AppWindow *receiver;

static void register_drop(void)
{
    WorkbenchBase = OpenLibrary((STRPTR)"workbench.library", 37);
    if (!WorkbenchBase || !(inbox = CreateMsgPort())) return;
    receiver = AddAppWindowA(1, 0, win, inbox, NULL);
    ui.drop = receiver != NULL;
}

static void dropped(int done)
{
    struct AppMessage *m;
    char path[SR_PATH+1];
    if (!inbox) return;
    while ((m = (struct AppMessage *)GetMsg(inbox))) {
        int ok = 0;
        if (!done && ui.layer != PATH_VIEW && !sr_busy() && m->am_Type == AMTYPE_APPWINDOW && m->am_NumArgs == 1) {
            struct WBArg *arg = m->am_ArgList;
            ok = arg && arg->wa_Lock && arg->wa_Name && *arg->wa_Name &&
                 NameFromLock(arg->wa_Lock, (STRPTR)path, sizeof path) &&
                 AddPart((STRPTR)path, arg->wa_Name, sizeof path);
        }
        ReplyMsg(&m->am_Message);
        if (done || ui.layer == PATH_VIEW) continue;
        if (sr_busy()) { message("Stop this search first"); continue; }
        if (!ok) { message("Drop one file, up to 255 bytes"); continue; }
        if (ui.layer) layer(LIST_VIEW);
        dialog = BROWSE;
        submit_path(path);
        view_tools();
    }
}

static void remove_drop(void)
{
    if (receiver) RemoveAppWindow(receiver);
    if (inbox) {
        dropped(1);
        DeleteMsgPort(inbox);
    }
    if (WorkbenchBase) CloseLibrary(WorkbenchBase);
}
#endif

static void run(void)
{
    struct IntuiMessage *msg;
    ULONG mask = 1UL << win->UserPort->mp_SigBit;
    if (port) mask |= 1UL << port->mp_SigBit;
#ifdef SR_CLASSIC
    if (inbox) mask |= 1UL << inbox->mp_SigBit;
#endif
    for (;;) {
#ifdef SR_WARPOS
        ULONG sig;
        if (sr_busy()) {
            sig = sr_poll(mask);
            if (!sr_busy()) controls();
            if (!(sig & (mask | SIGBREAKF_CTRL_C))) continue;
        } else sig = Wait(mask | SIGBREAKF_CTRL_C);
#else
        ULONG sig = sr_busy() && !sr_paused() ? SetSignal(0, SIGBREAKF_CTRL_C)
                              : Wait(mask | SIGBREAKF_CTRL_C);
#endif
        if (sig & SIGBREAKF_CTRL_C) return;
        while ((msg = GT_GetIMsg(win->UserPort))) {
            ULONG event = msg->Class;
            UWORD code = msg->Code;
            ULONG sec = msg->Seconds, micro = msg->Micros;
            int mx = msg->MouseX, my = msg->MouseY;
            int shift = msg->Qualifier & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT);
            int id = event == IDCMP_GADGETUP ? ((struct Gadget *)msg->IAddress)->GadgetID : -1;
            int scroller = msg->IAddress == (APTR)gad[ROWS];
            GT_ReplyIMsg(msg);
            switch (event) {
            case IDCMP_CLOSEWINDOW: return;
            case IDCMP_MENUPICK:
                pick_menu(code);
                if (closing) return;
                break;
            case IDCMP_GADGETUP:
                ui.touched = id;
                gadget(id, code);
                if (id != ROWS) view_tools();
                break;
            case IDCMP_VANILLAKEY: key(code); break;
            case IDCMP_MOUSEBUTTONS:
                if (code == SELECTDOWN) click(mx, my, shift, sec, micro);
                break;
            case IDCMP_GADGETDOWN:
            case IDCMP_MOUSEMOVE:
                if (scroller && !sr_busy() && !ui.layer) scroll(code*scroll_unit);
                break;
            case IDCMP_RAWKEY:
                if (code == 0x5f) action(ID_HELP, 0);
                else arrows(code, shift);
                break;
            case IDCMP_INTUITICKS:
                if (sr_busy()) view_tick();
                else if (ui.kind == LINKS_MODE && *value(FIND)) {
                    ui.kind = TEXT_MODE;
                    view_tools();
                    if (!*sr_path() && !ui.layer) view_results();
                } else if (ui.has_file != !!*value(SOURCE)) {
                    ui.has_file = !!*value(SOURCE);
                    view_tools();
                    if (!*sr_path()) view_scroll();
                }
                break;
            case IDCMP_REFRESHWINDOW:
                GT_BeginRefresh(win);
                view_refresh();
                GT_EndRefresh(win, TRUE);
                break;
            }
        }
        if (port) rexx(ui.layer == PATH_VIEW);
#ifdef SR_CLASSIC
        if (inbox) dropped(0);
#endif
#ifndef SR_WARPOS
        if (sr_busy() && !sr_paused()) {
            sr_step();
            if (!sr_busy()) controls();
        }
#endif
    }
}

static struct Gadget *last;


static void add(int id, int kind)
{
    struct NewGadget ng;
    struct TagItem tags[9];
    struct Box *b = ui.box+id;
    int n = 0;
    if (!last || !b->w) return;
    memset(&ng, 0, sizeof ng);
    ng.ng_LeftEdge = b->x;
    ng.ng_TopEdge = b->y;
    ng.ng_Width = b->w;
    ng.ng_Height = b->h;
    ng.ng_GadgetText = kind == BUTTON_KIND ? (STRPTR)"" : NULL;
    ng.ng_TextAttr = &font;
    ng.ng_GadgetID = id;
    ng.ng_VisualInfo = visual;
    switch (kind) {
    case STRING_KIND:
        tags[n].ti_Tag = GTST_MaxChars;
        tags[n++].ti_Data = id == SOURCE ? SR_PATH : SR_TEXT;
        break;
    case SCROLLER_KIND:
        tags[n].ti_Tag = PGA_Freedom;
        tags[n++].ti_Data = LORIENT_VERT;
        tags[n].ti_Tag = GA_Immediate;
        tags[n++].ti_Data = TRUE;
        tags[n].ti_Tag = GA_RelVerify;
        tags[n++].ti_Data = TRUE;
        tags[n].ti_Tag = GTSC_Arrows;
        tags[n++].ti_Data = 9;
        tags[n].ti_Tag = GTSC_Total;
        tags[n++].ti_Data = ui.lines;
        tags[n].ti_Tag = GTSC_Visible;
        tags[n++].ti_Data = ui.lines;
        break;
    }
    tags[n].ti_Tag = TAG_DONE;
    last = gad[id] = CreateGadgetA(kind, last, &ng, tags);
}

static const char *cpu_name(void)
{
#if defined(__amigaos4__)
    return "AmigaOS 4   PowerPC";
#elif defined(SR_WARPOS)
    return "WarpOS   PowerPC";
#elif SR_REQUIRED == AFF_68060
    return "68060";
#elif SR_REQUIRED == AFF_68040
    return "68040";
#elif SR_REQUIRED == AFF_68030
    return "68030";
#elif SR_REQUIRED == AFF_68020
    return "68020";
#else
    return "68000";
#endif
}

#include "layout.h"

static int window(struct Screen *scr)
{
    int w = scr->Width, h = scr->Height, i;
    ULONG events = SCROLLERIDCMP | ARROWIDCMP | BUTTONIDCMP | STRINGIDCMP |
                   IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | IDCMP_MENUPICK |
                   IDCMP_VANILLAKEY | IDCMP_RAWKEY;
    if (!view_layout(&w, &h, scr->WBorLeft, scr->WBorTop + scr->Font->ta_YSize,
                     scr->WBorRight, scr->WBorBottom)) return 0;
    visual = GetVisualInfoA(scr, NULL);
    if (!visual) return 0;
    last = CreateContext(&first);
    for (i = 0; i < NUM_GADGETS; ++i)
        add(i, i == SOURCE || i == FIND || i == FILTER ? STRING_KIND :
               i == ROWS ? SCROLLER_KIND : BUTTON_KIND);
    if (!last) return 0;
    win = OpenWindowTags(NULL, WA_PubScreen, scr, WA_Left, (scr->Width-w)/2,
             WA_Top, (scr->Height-h)/2, WA_Width, w, WA_Height, h,
             WA_Title, version+6, WA_Flags, WFLG_DRAGBAR | WFLG_CLOSEGADGET |
             WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_SMART_REFRESH,
             WA_IDCMP, events, WA_Gadgets, first, TAG_DONE);
    if (!win) return 0;
    open_port();
    if (!view_open(win, &font, cpu_name(), port != NULL)) return 0;
    {
        for (i = 0; i <= FILTER; ++i) {
            struct StringInfo *info;
            if (i != SOURCE && i != FIND && i != FILTER) continue;
            info = (struct StringInfo *)gad[i]->SpecialInfo;
            if (info->Extension && (gad[i]->Flags & GFLG_STRINGEXTEND ||
                gad[i]->Activation & GACT_STRINGEXTEND))
                view_field(info->Extension);
        }
    }
#ifdef SR_CLASSIC
    register_drop();
#endif
    menu = CreateMenusA(actions, NULL);
    if (menu && LayoutMenusA(menu, visual, NULL)) SetMenuStrip(win, menu);
    GT_RefreshWindow(win, NULL);
    set_string(SOURCE, "");
    set_string(FIND, "");
    set_string(FILTER, "");
    controls();
    view_refresh();
    return 1;
}

static void initial_path(int argc, char **argv)
{
    char path[SR_PATH+1];
    if (WBenchMsg && WBenchMsg->sm_NumArgs > 1) {
        struct WBArg *arg = WBenchMsg->sm_ArgList + 1;
        if (NameFromLock(arg->wa_Lock, (STRPTR)path, sizeof path) &&
            AddPart((STRPTR)path, arg->wa_Name, sizeof path)) set_string(SOURCE, path);
        else message("Cannot resolve Workbench path");
    } else if (argc > 1) {
        if (strlen(argv[1]) <= SR_PATH) set_string(SOURCE, argv[1]);
        else message("Path too long");
    }
    if (ui.has_file) {
        view_refresh();
        message("Choose a search and press Scan");
    }
}

static void startup_error(const char *why)
{
    if (!WBenchMsg) puts(why);
#ifdef __amigaos4__
    else if (IIntuition) {
#else
    else if (IntuitionBase) {
#endif
        struct EasyStruct alert = {.es_StructSize = sizeof alert,
                                   .es_Title = (STRPTR)"StringRipper",
                                   .es_TextFormat = (STRPTR)why, .es_GadgetFormat = (STRPTR)"OK"};
        EasyRequestArgs(NULL, &alert, NULL, NULL);
    }
}

#ifdef SR_WARPOS
static int application(int argc, char **argv)
#else
int main(int argc, char **argv)
#endif
{
    struct Screen *scr;
    int result = 10;
#if SR_REQUIRED
    if (!(SysBase->AttnFlags & SR_REQUIRED)) {
        if (WBenchMsg)
            IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
        startup_error("CPU not detected. Use the 68000 build.");
        if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
        return 10;
    }
#endif
    if (argc == 2 && !strcmp(argv[1], "--version")) {
#if defined(__amigaos4__) || defined(SR_WARPOS)
        puts(version + 6);
#else
        printf("%s (%s)\n", version + 6, cpu_name());
#endif
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "--batch")) {
        result = batch(argc, argv);
        sr_release();
        return result;
    }
#ifdef __amigaos4__
    if (!argc) WBenchMsg = (struct WBStartup *)argv;
    IIntuition = open_interface(&IntuitionBase, "intuition.library");
    IGadTools = open_interface(&GadToolsBase, "gadtools.library");
    if (IIntuition && IGadTools && (scr = LockPubScreen(NULL))) {
#else
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    GadToolsBase = OpenLibrary((STRPTR)"gadtools.library", 37);
    if (IntuitionBase && GadToolsBase && (scr = LockPubScreen(NULL))) {
#endif
        int ok = window(scr);
        UnlockPubScreen(NULL, scr);
        if (ok) {
            initial_path(argc, argv);
            run();
            result = 0;
        }
    }
    if (port) {
        RemPort(port);
        rexx(1);
        free_port(port);
    }
    sr_release();
#ifdef __amigaos4__
    close_interface(RexxSysBase, IRexxSys);
#else
    if (RexxSysBase) CloseLibrary((struct Library *)RexxSysBase);
#endif
    free_panels();
#ifdef SR_CLASSIC
    remove_drop();
#endif
    if (win && menu) ClearMenuStrip(win);
    if (menu) FreeMenus(menu);
    if (win) CloseWindow(win);
    if (first) FreeGadgets(first);
    view_close();
    if (visual) FreeVisualInfo(visual);
#ifdef __amigaos4__
    close_interface(AslBase, IAsl);
    close_interface(GadToolsBase, IGadTools);
    if (result) startup_error("Cannot open StringRipper. Use a 640 x 200 screen or larger.");
    close_interface(IntuitionBase, IIntuition);
#else
    if (AslBase) CloseLibrary(AslBase);
    if (GadToolsBase) CloseLibrary(GadToolsBase);
    if (result) startup_error("Cannot open StringRipper.\nUse OS 2.04+ and a 640 x 200 screen.");
    if (IntuitionBase) CloseLibrary((struct Library *)IntuitionBase);
#endif
    view_clip_close();
    return result;
}

#ifdef SR_WARPOS
int main(int argc, char **argv)
{
    int rc;
    UtilityBase = (struct UtilityBase *)OpenLibrary((STRPTR)"utility.library", 37);
    rc = application(argc, argv);
    if (UtilityBase) CloseLibrary((struct Library *)UtilityBase);
    return rc;
}
#endif
