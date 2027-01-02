#include <stdio.h>
#include <string.h>
#ifdef SR_WARPOS
#include <stdarg.h>
#define __REG__(r,p) p
#pragma amiga-align
#endif
#include <exec/exec.h>
#include <exec/memory.h>
#include <devices/clipboard.h>
#include <intuition/screens.h>
#include <intuition/sghooks.h>
#include <libraries/iffparse.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/iffparse.h>
#ifdef SR_WARPOS
#pragma default-align
#endif
#include "sr.h"
#include "view.h"

#ifdef __amigaos4__
struct Library *GfxBase;
struct GraphicsIFace *IGraphics;
struct IFFParseIFace *IIFFParse;
#else
struct GfxBase *GfxBase;
#endif
struct Library *IFFParseBase;

struct Layout ui;
static struct RastPort rp;
static struct TextFont *type;
static struct ColorMap *map;
static const char *platform;
static int online, acquired, ink, displayed, colour_ui, page_count;
static char searched[SR_TEXT+1];
static unsigned long used_k;
static char note[96], heading[40] = "MATCH";
static unsigned long size_hint, last_position, last_progress;
enum { BASE, PANEL, BAND, SELECT, ACCENT, MUTED, PAPER, READY, EDGE, ACTIVE, MARK, NUM_PENS };
static int pen[NUM_PENS];

#ifdef SR_WARPOS
#include "warp.h"
static struct Drawing batch;
static struct Hook render = {{0}, sr_paint, NULL, NULL};

static void present(void)
{
    if (!batch.count) return;
    batch.gfx = GfxBase;
    batch.port = &rp;
    CallHookPkt(&render, NULL, &batch);
    batch.count = 0;
    ink = -1;
}

static struct Paint *reserve(int id, int x, int y)
{
    struct Paint *op;
    if (batch.count == SR_PAINT_OPS) present();
    op = &batch.ops[batch.count++];
    op->pen = pen[id];
    op->x = x;
    op->y = y;
    return op;
}
#else
#define present()
#endif

static void palette(struct DrawInfo *info)
{
    static const unsigned long rgb[] = {
        0x12121a, 0x1a1a24, 0x22222e, 0x6d5fe8, 0x94a3ff, 0x9898b0, 0xe8e8f0,
        0x78dfbd, 0x4a4a62
    };
    static struct TagItem tags[] = {
        {OBP_Precision, PRECISION_IMAGE}, {OBP_FailIfBad, TRUE}, {TAG_DONE, 0}
    };
    const UWORD *p = info->dri_Pens;
    int i;
    if (info->dri_Depth >= 4 && ((struct Library *)GfxBase)->lib_Version >= 39) {
        int wanted = info->dri_Depth == 4 ? MUTED : ACTIVE;
        for (i = 0; i < wanted; ++i) {
            unsigned long c = rgb[i];
            LONG id = ObtainBestPenA(map, (c >> 16) * 0x01010101UL,
                      ((c >> 8) & 255) * 0x01010101UL, (c & 255) * 0x01010101UL, tags);
            if (id < 0) break;
            pen[acquired++] = id;
        }
        if (acquired >= MUTED) {
            if (acquired <= MUTED) pen[MUTED] = pen[ACCENT];
            if (acquired <= PAPER) pen[PAPER] = p[SHINEPEN];
            if (acquired <= READY) pen[READY] = pen[ACCENT];
            if (acquired <= EDGE) pen[EDGE] = pen[ACCENT];
            colour_ui = 1;
            pen[ACTIVE] = p[SHINEPEN] == pen[SELECT] ? pen[PAPER] : p[SHINEPEN];
            pen[MARK] = pen[ACCENT];
            return;
        }
        while (acquired) ReleasePen(map, pen[--acquired]);
    }
    colour_ui = 0;
    pen[BASE] = pen[PANEL] = p[SHADOWPEN];
    pen[BAND] = p[FILLPEN];
    pen[PAPER] = p[SHINEPEN];
    pen[MUTED] = p[BACKGROUNDPEN];
    if (pen[PAPER] == pen[BASE]) pen[PAPER] = pen[MUTED];
    if (pen[PAPER] == pen[BASE]) pen[PAPER] = pen[BASE] ? 0 : 1;
    if (pen[MUTED] == pen[BASE]) pen[MUTED] = pen[PAPER];
    pen[ACCENT] = pen[SELECT] = pen[PAPER];
    pen[MARK] = pen[BAND] == pen[BASE] ? pen[PAPER] : pen[BAND];
    pen[READY] = pen[MARK];
    pen[EDGE] = pen[MUTED];
    pen[ACTIVE] = p[FILLTEXTPEN];
    if (pen[ACTIVE] == pen[BAND])
        pen[ACTIVE] = pen[BAND] == pen[BASE] ? pen[PAPER] : pen[BASE];
}

#include "face.h"

void view_field(struct StringExtend *ext)
{
    if (ui.large) ext->Font = type;
    if (colour_ui && pen[BASE] < 256 && pen[PAPER] < 256 && pen[BAND] < 256) {
        ext->Pens[0] = ext->ActivePens[0] = pen[PAPER];
        ext->Pens[1] = pen[BASE];
        ext->ActivePens[1] = pen[BAND];
    }
}

int view_open(struct Window *win, struct TextAttr *font, const char *cpu, int owner)
{
    struct Screen *scr = win->WScreen;
    struct DrawInfo *info;
    GfxBase = (void *)OpenLibrary((STRPTR)"graphics.library", 37);
    if (!GfxBase) return 0;
#ifdef __amigaos4__
    IGraphics = (void *)GetInterface(GfxBase, "main", 1, NULL);
    if (!IGraphics) return 0;
#endif
    type = ui.large ? large_type() : OpenFont(font);
    if (!type || !(info = GetScreenDrawInfo(scr))) return 0;
    map = scr->ViewPort.ColorMap;
    palette(info);
    FreeScreenDrawInfo(scr, info);
    rp = *win->RPort;
    SetFont(&rp, type);
    SetDrMd(&rp, JAM1);
    ink = -1;
    online = owner;
    platform = cpu;
    return 1;
}

#ifdef SR_CLASSIC
static struct IOClipReq clip;
static struct MsgPort *channel;

void view_clip_close(void)
{
    int i;
    if (!channel) return;
    for (i = 0; i < 8 && (AvailMem(MEMF_PUBLIC) < 65536 ||
                         AvailMem(MEMF_PUBLIC|MEMF_LARGEST) < 32768); ++i) Delay(5);
    CloseDevice((struct IORequest *)&clip);
    DeleteMsgPort(channel);
    channel = NULL;
}
#else
static struct ClipboardHandle *clipboard;

void view_clip_close(void)
{
    if (clipboard) CloseClipboard(clipboard);
#ifdef __amigaos4__
    if (IIFFParse) DropInterface((struct Interface *)IIFFParse);
#endif
    if (IFFParseBase) CloseLibrary(IFFParseBase);
}

#endif

void view_close(void)
{
    while (acquired) ReleasePen(map, pen[--acquired]);
    if (face) {
        if (face->type.tf_Extension) StripFont(&face->type);
        FreeVec(face);
    } else if (type) CloseFont(type);
#ifdef __amigaos4__
    if (IGraphics) DropInterface((struct Interface *)IGraphics);
#endif
    if (GfxBase) CloseLibrary((struct Library *)GfxBase);
}

static void colour(int id)
{
    if (ink != pen[id]) SetAPen(&rp, ink = pen[id]);
}

static void fill(int x, int y, int w, int h, int id)
{
    if (w <= 0 || h <= 0) return;
#ifdef SR_WARPOS
    if (UtilityBase) {
        struct Paint *op = reserve(id, x, y);
        op->right = x + w - 1;
        op->bottom = y + h - 1;
        op->length = 0;
        return;
    }
#endif
    colour(id);
    RectFill(&rp, x, y, x + w - 1, y + h - 1);
}

static void text(int x, int y, int id, const char *s, int max)
{
    int n = 0;
    while (n < max && s[n]) ++n;
    if (n < 1) return;
#ifdef SR_WARPOS
    if (UtilityBase && n <= SR_TEXT) {
        struct Paint *op = reserve(id, x, y + type->tf_Baseline);
        op->length = n;
        memcpy(op->text, s, n);
        return;
    }
    present();
#endif
    colour(id);
    Move(&rp, x, y + type->tf_Baseline);
    Text(&rp, (STRPTR)s, n);
}

static void pill(int x, int y, int w, int h, int bg)
{
    int r = h >= 22 ? 4 : h >= 10 ? 2 : 1;
    fill(x+r, y, w-2*r, h, bg);
    fill(x+1, y+r/2, w-2, h-2*(r/2), bg);
    if (r == 4) fill(x+2, y+1, w-4, h-2, bg);
    fill(x, y+r, w, h-2*r, bg);
}

static void logo(int x, int y)
{
    int i, pass, s = ui.large ? 2 : 1;
    for (i = 0; i < 2; ++i) {
        WORD path[] = {x+6,y, x+12,y, x+15,y+2*s, x+9,y+7*s,
                       x+3,y+7*s, x,y+5*s};
        colour(i ? PAPER : MARK);
        for (pass = 0; pass <= s; ++pass) {
            int k;
            Move(&rp, x, y+5*s+pass);
            PolyDraw(&rp, 6, path);
            for (k = 1; k < 12; k += 2) ++path[k];
        }
        x += 8;
        y += 4*s;
    }
}

static int band_text(void)
{
    return colour_ui ? ACCENT : ACTIVE;
}

static void center(int x, int y, int w, int h, int id, const char *s)
{
    int n = strlen(s);
    if (n*8 > w) n = w/8;
    text(x+(w-8*n)/2, y+(h-ui.glyph)/2, id, s, n);
}

static void memory(void)
{
    int x = ui.left+(ui.wide ? 254 : 205);
    int w = ui.box[ID_SAMPLE].x-x-(ui.wide ? 206 : 115);
    int y = ui.head+(ui.fields-ui.head-2-ui.glyph)/2;
    unsigned long total = (sr_budget()+1023)>>10;
    char buf[40];
    used_k = (sr_used()+1023)>>10;
    if (w < 88) return;
    fill(x, y, w, ui.glyph, BASE);
    if (total) {
        snprintf(buf, sizeof buf, "RAM %lu/%luK", used_k, total);
        if (w >= 54+8*(int)strlen(buf)) {
            int k = used_k*46/total, top = y+(ui.glyph-6)/2;
            if (!k && used_k) k = 1;
            fill(x, top, 46, 6, colour_ui ? BAND : MUTED);
            fill(x, top, k, 6, used_k*10 >= total*9 ? ACCENT : READY);
            x += 54;
            w -= 54;
        }
    } else strcpy(buf, "RAM Auto");
    text(x, y, MUTED, buf, w/8);
}

static void banner(void)
{
    int x = ui.left, h = ui.fields-ui.head;
    int y = ui.head+(h-ui.glyph-2)/2;
    const char *port = ui.wide ? (online ? "ARexx  STRINGRIPPER" : "ARexx  Local only") :
                              (online ? "ARexx" : "Local");
    int end = ui.box[ID_SAMPLE].x-16-8*(int)strlen(port);
    fill(x, ui.head, ui.right-x, h, BASE);
    logo(x+6, ui.head+(h-(ui.large ? 26 : 14))/2);
    text(x+38, y, PAPER, "StringRipper", 12);
    text(x+39, y, PAPER, "StringRipper", 12);
    pill(x+144, y-2, 54, ui.glyph+4, BAND);
    text(x+151, y, band_text(), platform, 5);
    memory();
    pill(end-12, y+(ui.glyph-6)/2, 6, 6, online ? READY : MUTED);
    text(end, y, online ? PAPER : MUTED, port, 23);
    fill(x, ui.fields-2, ui.right-x, 1, colour_ui ? EDGE : MUTED);
}

int view_enabled(int id)
{
    if (ui.layer == PATH_VIEW)
        return id == SOURCE || id == ID_HELP || id == ID_PICK || id == ID_QUIT;
    if (sr_busy()) return id == CANCEL || id == ID_PAUSE || id == ID_QUIT;
    if (id == CANCEL || id == ID_PAUSE) return 0;
    if (id == COPY || id == ID_COPYALL || id == EXPORT || id == ID_DETAIL ||
        (id >= ID_COPYFILE && id <= ID_FILTERHIT) ||
        (id >= ID_FIRST && id <= ID_LAST)) return ui.selected >= 0;
    if (id == ID_UNIQUE || id == ID_ORDER || id == ID_ALL ||
        (id >= ID_SORT && id < ID_OUT)) return sr_total() > 0;
    return 1;
}

static void plate(int x, int y, int w, int h, const char *s, int hot, int off, int mark)
{
    int bg = hot ? SELECT : colour_ui && !off ? BAND : PANEL;
    int fg = hot ? (colour_ui ? ACTIVE : BASE) : off ? MUTED : PAPER;
    int mid = y+h/2;
    int border = hot ? ACCENT : off ? (colour_ui ? BAND : PANEL) : colour_ui ? EDGE : MUTED;
    pill(x, y, w, h, border);
    pill(x+1, y+1, w-2, h-2, bg);
    if (mark == 1) {
        int p = x+w-13;
        fill(p, mid-1, 7, 1, fg);
        fill(p+1, mid, 5, 1, fg);
        fill(p+2, mid+1, 3, 1, fg);
        w -= 11;
    }
    if (mark == 2) {
        fill(x+6, mid-4, 8, 8, fg);
        if (!hot) fill(x+7, mid-3, 6, 6, bg);
        x += 13;
        w -= 13;
    }
    center(x, y, w, h, fg, s);
}

static int repaint;
static struct {
    char text[24];
    int flags;
} painted[NUM_GADGETS];

static void button(int id, const char *s, int hot, int mark)
{
    struct Box *b = ui.box+id;
    int off = !view_enabled(id);
    int flags = off+hot*2;
    if (!b->w) return;
    if (!repaint && ui.touched != id && painted[id].flags == flags && !strcmp(painted[id].text, s))
        return;
    painted[id].flags = flags;
    snprintf(painted[id].text, sizeof painted[id].text, "%s", s);
    fill(b->x, b->y, b->w, b->h, PANEL);
    plate(b->x, b->y, b->w, b->h, s, hot && !off, off, mark);
}

static void fields(int row, int field)
{
    static const char *labels[] = {"File","Search","Filter"};
    struct Box *b = ui.box+field;
    int x = ui.left, y = b->y, h = ui.button;
    char step[] = "1";
    fill(x, y, b->x-x, h, PANEL);
    fill(b->x+b->w, y, ui.right-b->x-b->w, h, PANEL);
    fill(x, y+h, ui.right-x, ui.stride-h, PANEL);
    step[0] += row;
    if (ui.wide) {
        pill(x+4, y, 24, h, BAND);
        center(x+4, y, 24, h, band_text(), step);
        x += 34;
    } else {
        text(x+2, y+(h-ui.glyph)/2, ACCENT, step, 1);
        x += 17;
    }
    text(x, y+(h-ui.glyph)/2, PAPER, labels[row], 6);
}

static void navigation(void);

void view_tools(void)
{
    static const char *nav[] = {"First","Prev","Next","Last","|<","<",">",">|"};
    int i, wide = ui.wide;
    char s[28];
    if (repaint) {
        fields(0, SOURCE);
        fields(1, FIND);
        fields(2, FILTER);
    }
    button(ID_SAMPLE, wide ? "Try example" : "Example", 0, 0);
    button(ID_HELP, ui.layer ? "Back" : "Help", ui.layer != 0, 0);
    button(BROWSE, wide ? "Browse..." : "Browse", 0, 0);
    snprintf(s, sizeof s, wide ? "Type: %s" : "%s", sr_format());
    button(FORMAT, s, 0, 1);
    button(SCAN, "Scan", ui.has_file, 0);
    button(ID_PAUSE, sr_paused() ? "Resume" : "Pause", sr_paused(), 0);
    button(CANCEL, "Stop", sr_busy(), 0);
    button(ID_LINKS, "Links", ui.kind == LINKS_MODE, 0);
    button(ID_TEXT, "Text", ui.kind == TEXT_MODE, 0);
    button(RX, "Regex", ui.kind == REGEX_MODE, 0);
    button(ID_PRESET, "Presets", ui.layer == TOOLS_VIEW, 0);
    snprintf(s, sizeof s, wide ? "Encoding: %s" : "%s", sr_mode());
    button(MODE, s, 0, 1);
    button(CASE, wide ? "Match case" : "Case", sr_case(), 2);
    button(ID_SCOPE, sr_scope() ? (wide ? "File name" : "File") : "Value", 0, 1);
    button(APPLY, "Apply", 0, 0);
    button(RESET, "Clear", 0, 0);
    button(ID_UNIQUE, "Unique", sr_unique(), 2);
    button(COPY, wide ? "Copy value" : "Copy", 0, 0);
    button(EXPORT, wide ? "Export..." : "Export", 0, 0);
    if (!ui.compact) {
        if (repaint) fill(ui.left, ui.nav, ui.right-ui.left, ui.foot-ui.nav, PANEL);
        for (i = 0; i < 4; ++i) button(ID_FIRST+i, nav[i+(wide ? 0 : 4)], 0, 0);
        button(ID_DETAIL, ui.layer == ZOOM_VIEW ? "Back" : "Details", ui.layer == ZOOM_VIEW, 0);
        snprintf(s, sizeof s, wide ? "Order: %s" : "%s", sort_labels[sr_order()]);
        button(ID_ORDER, s, 0, 1);
        button(ID_NEW, "New", 0, 0);
        button(ID_COPYALL, "Copy all", 0, 0);
        snprintf(s, sizeof s, wide ? "Save as %s" : "%s", save_labels[ui.output]);
        button(ID_SAVEAS, s, 0, 1);
        if (repaint) navigation();
    }
    ui.touched = -1;
    present();
}

static int file_column(void)
{
    return sr_packed() ? (ui.edge-ui.left >= 800 ? 192 : 136) : 0;
}

static void caption(void)
{
    int l = ui.left, h = ui.list-ui.caption;
    int y = ui.caption+(h-ui.glyph)/2, id = band_text();
    int extra = file_column(), copies = sr_unique() ? 80 : 0;
    char count[40];
    int end;
    fill(l, ui.caption, ui.edge-l, h, BAND);
    snprintf(count, sizeof(count), "%s%d %s", *sr_filter() ? "Filtered " : "",
             sr_count(), sr_unique() ? "unique" : sr_count() == 1 ? "row" : "rows");
    end = ui.edge-10-8*(int)strlen(count);
    text(l+10, y, id, "BYTE OFFSET", 11);
    if (extra) text(l+112, y, id, "MEMBER", 6);
    if (copies) text(l+112+extra+24, y, id, "COUNT", 5);
    text(l+112+extra+copies, y, id, heading, (end-l-120-extra-copies)/8);
    text(end, y, id, count, 35);
}

static void preview(int x, int y, int fg, const char *s, int len, int max)
{
    if (len <= max) text(x, y, fg, s, max);
    else {
        text(x, y, fg, s, max-3);
        text(x+8*(max-3), y, fg, "...", 3);
    }
}

static void highlight(int x, int y, const char *s, int start, int count, int pos, int selected)
{
    int bg, fg, at = pos-start, end;
    if (pos < 0 || at >= count) return;
    end = at+(int)strlen(sr_filter());
    if (at < 0) at = 0;
    if (end > count) end = count;
    if (end <= at) return;
    bg = colour_ui ? READY : selected ? BASE : PAPER;
    fg = !colour_ui && selected ? PAPER : BASE;
    fill(x+8*at, y, (end-at)*8, ui.glyph, bg);
    text(x+8*at, y, fg, s+start+at, end-at);
}

static void value_preview(int x, int y, int index, int active, const char *s, int max)
{
    int len = sr_length(index);
    int pos = active ? ui.mark : sr_mark(index);
    int start = 0, count;
    if (pos >= 0 && len > max && pos+(int)strlen(sr_filter()) > max-3 && pos > 6) {
        start = pos-6;
        if (len-start < max-3) start = len-(max-3);
        text(x, y, active ? (colour_ui ? ACTIVE : BASE) : MUTED, "...", 3);
        max -= 3;
        x += 24;
    }
    count = len-start;
    preview(x, y, active ? (colour_ui ? ACTIVE : BASE) : PAPER, s+start, count, max);
    highlight(x, y, s, start, count > max ? max-3 : count, pos, active);
}

static void row(int index, int erase)
{
    int active = index == ui.selected;
    int l = ui.left, right = ui.edge-18, y = ui.list+(index-ui.first)*ui.step;
    int selected_ink = colour_ui ? ACTIVE : BASE;
    int extra = file_column(), count = sr_unique() ? 80 : 0;
    int max = (right-l-119-extra-count)/8;
    const char *value = sr_row(index);
    char number[16];
    if (index < ui.first || index >= ui.first+ui.lines || index >= sr_count()) return;
    if (active || erase || ((index&1) && colour_ui)) {
        int id = active ? SELECT : (index&1) && colour_ui ? PANEL : BASE;
        fill(l, y, right-l, ui.step, id);
        if (!active && colour_ui) fill(l, y, 100, ui.step, PANEL);
    }
    if (active) fill(l, y, 4, ui.step, colour_ui ? ACCENT : BASE);
    y += (ui.step-ui.glyph)/2;
    snprintf(number, sizeof number, "%10lu", sr_offset(index));
    text(l+10, y, active ? selected_ink : MUTED, number, 10);
    if (extra) {
        const char *s = sr_member(index), *leaf = strrchr(s, '/');
        if (leaf && leaf[1]) s = leaf+1;
        preview(l+112, y, active ? selected_ink : ACCENT, s, strlen(s), (extra-8)/8);
    }
    if (count) {
        snprintf(number, sizeof number, "%8d", sr_copies(index));
        text(l+112+extra, y, active ? selected_ink : MUTED, number, 8);
    }
    value_preview(l+112+extra+count, y, index, active, value, max);
}

static const char *scan_hint(void)
{
    const char *s = sr_status();
    if (!strncmp(s, "COMPLEX", 7)) return "Simplify the regex";
    if (!strncmp(s, "CANCELLED", 9)) return "Scan stopped";
    if (!strncmp(s, "LIMIT", 5)) return "RAM limit. Partial results";
    if (!strncmp(s, "MEMORY", 6)) return "More free RAM needed";
    if (!strncmp(s, "BAD ARCHIVE", 11)) return "Check archive or try Raw";
    if (!strncmp(s, "UNSUPPORTED", 11)) return "Unsupported format. Try Raw";
    if (!strncmp(s, "ARCHIVE LIMIT", 13)) return "Try a smaller archive";
    return "Could not read the file";
}


static const char *help[][6] = {
    {"First steps",
     "1  Browse for a file or choose Example to see eight links.",
     "2  Select Links or enter Text or Regex in the box beside it.",
     "3  Press Scan. Stop ends the job. Pause keeps your place.",
     "4  Click a row for its value, source and byte position.",
     "Right mouse button opens the menus. Esc returns to the list."},
    {"Search options",
     "Auto recognises ZIP, LhA, LZH, ADF and DMS by extension.",
     "Choose Raw to read bytes. Select a format for other names.",
     "ASCII reads bytes. PETSCII and Shifted convert C64 text.",
     "Use UTF16LE or UTF16BE for aligned pairs. Case matches A-Z.",
     "Use Presets for a pattern. File can save or load your own."},
    {"Working with results",
     "Filter by Value or File. Clear shows all stored hits.",
     "Unique groups identical values. Count shows occurrences.",
     "Order sorts the list. Input restores the original order.",
     "Copy takes one value. Copy all takes the visible list.",
     "Export writes visible rows. Choose TSV, TXT, CSV or JSON."},
    {"Shortcuts outside text fields",
     "B Browse   P File   F Find   S Scan   Space Pause   Esc Stop",
     "U Links    X Regex  M Mode   T Type   C Case        D Demo",
     "L Filter   A Apply  R Clear  Y Copy   E Export      H Help",
     "Up / Down select   Left / Right page   Shift for first / last",
     "I File or value   [ ] Detail pages   Return opens details"},
    {"About StringRipper",
     "Local file search on classic Amiga. No network required.",
     "One file or archive at a time. Search text up to 127 bytes.",
     "The result list grows with free RAM. LIMIT means incomplete.",
     "Use the supplied StringRipper.guide for all commands.",
     "The first window owns STRINGRIPPER. Others work locally."}
};

static const char *input_labels[] = {"ASCII","PETSCII","Shifted","UTF-16 LE","UTF-16 BE"};
static const char *format_labels[] = {"Auto","Raw bytes","ZIP","LhA / LZH","ADF","DMS"};
static const char *scope_labels[] = {"Match value","File or archive member"};
static const char *export_labels[] = {"TSV  -  with byte offsets","TXT  -  values only",
                                     "CSV  -  spreadsheet table","JSON  -  structured records"};
static const char *order_desc[] = {"Original order","Value A-Z","File A-Z","Byte offset"};

int view_options(int id)
{
    return id == FORMAT ? 6 : id == MODE ? 5 : id == ID_SCOPE ? 2 : 4;
}

static int option_box(int i, int x, int y, int draw)
{
    int left = ui.left+6, gap = ui.gap, span = ui.edge-left-24;
    int w = (span-gap)/2, h = ui.button;
    int l = left+(i%2)*(w+gap);
    int top = ui.caption+gap+ui.glyph+4+i/2*(h+gap);
    const char *s = ui.option == FORMAT ? format_labels[i] :
                    ui.option == MODE ? input_labels[i] : ui.option == ID_SCOPE ? scope_labels[i] :
                    ui.option == ID_ORDER ? order_desc[i] : export_labels[i];
    if (draw) plate(l, top, w, h, s, ui.cursor == i, 0, 0);
    return x >= l && x < l+w && y >= top && y < top+h;
}

static void options(int max)
{
    int i, n = view_options(ui.option);
    int x = ui.left+8, y = ui.caption+ui.gap;
    const char *title = ui.option == FORMAT ? "File type" :
                        ui.option == MODE ? "Text encoding" : ui.option == ID_SCOPE ? "Filter by" :
                        ui.option == ID_ORDER ? "Order results" :
                        ui.option == EXPORT ? "Export visible rows to a new file" : "Choose the export format";
    const char *hint = ui.option == FORMAT ? "Auto uses the extension. Raw reads the original bytes." :
                       ui.option == MODE ? "ASCII includes Latin-1. UTF-16 reads aligned byte pairs." :
                       ui.option == ID_SCOPE ? "Use the Filter box to narrow the stored results." :
                       ui.option == ID_ORDER ? "Input restores scan order without another search." :
                       "Export never replaces existing files.";
    text(x, y, ACCENT, title, max);
    for (i = 0; i < n; ++i) option_box(i, 0, 0, 1);
    y += ui.glyph+5+((n+1)/2)*(ui.button+ui.gap);
    if (y+ui.glyph < ui.end) text(x, y, MUTED, hint, max);
}

static int first_steps(int x, int y, int draw)
{
    int w = ui.edge-ui.left-18, h = ui.detail-ui.list;
    int big = ui.large, step = big ? 24 : 12;
    int mid = ui.left+w/2, from = ui.list+(h-2*step-ui.button-ui.gap)/2;
    int l = mid-166, top = from+step*2+ui.gap;
    int first = ui.has_file ? SCAN : BROWSE;
    const char *label = ui.has_file ? "Scan file" : "Browse files...";
    const char *note = ui.has_file ? "Choose a search above or start with these settings." :
                       ui.drop ? "Drop a file here, browse, or try eight sample links." :
                                 "Open a file or try eight sample links.";
    const char *heading = ui.kind == LINKS_MODE ? "Find links" :
                          ui.kind == TEXT_MODE ? "Find text" : "Find a pattern";
    if (*sr_path() || sr_busy() || h < 2*step+ui.button+ui.gap+6) return -1;
    if (big && h >= 222) {
        static const char *names[] = {"Links","Text","Regex"};
        static const char *hints[] = {"Web addresses","Word or phrase","Text patterns"};
        static const int actions[] = {ID_LINKS, ID_TEXT, RX};
        int i, width = w > 660 ? 202 : 164, gap = 12;
        from -= 52;
        top = from+step*2+14;
        for (i = 0; i < 3; ++i) {
            int at = mid-width/2+(i-1)*(width+gap);
            int y0 = top+ui.button+38, hot = i == ui.kind;
            if (draw) {
                pill(at, y0, width, 64, hot ? ACCENT : EDGE);
                pill(at+1, y0+1, width-2, 62, hot ? BAND : PANEL);
                center(at, y0+5, width, 28, hot ? band_text() : PAPER, names[i]);
                center(at, y0+31, width, 26, hot ? (acquired ? PAPER : ACTIVE) : MUTED, hints[i]);
            }
            if (x >= at && x < at+width && y >= y0 && y < y0+64) return actions[i];
        }
    }
    if (draw) {
        center(ui.left, from, w, step, PAPER, heading);
        center(ui.left+1, from, w, step, PAPER, heading);
        center(ui.left, from+step, w, step, MUTED, note);
        plate(l, top, 160, ui.button, label, 1, 0, 0);
        plate(mid+6, top, 160, ui.button, "Try example", 0, 0, 0);
    }
    if (y >= top && y < top+ui.button) {
        if (x >= l && x < l+160) return first;
        if (x >= mid+6 && x < mid+166) return ID_SAMPLE;
    }
    return 0;
}

static int card(int i, int x, int y, int draw)
{
    int l = ui.left+6, right = ui.edge-24;
    int head = ui.caption+ui.gap;
    int hi = ui.layer == TOOLS_VIEW;
    int cols = hi ? 2 : 5, gap = ui.gap;
    int w = (right-l-(cols-1)*gap)/cols;
    int h = ui.button, step = h+gap;
    int top, at;
    const char *labels[] = {"Start","Search","Results","Keys","About"};
    if (hi) {
        int room = ui.end-head-ui.glyph-3;
        if (room < 4*step) step = room/4;
        if (step < h+2) h = step-2;
        if (step > h+gap+ui.glyph) step = h+gap+ui.glyph;
        top = head+ui.glyph+3+(i/2)*step;
    } else top = head;
    at = l+(i%cols)*(w+gap);
    if (draw) {
        plate(at, top, w, h, hi ? sr_patterns[i][0] : labels[i],
              hi ? i == ui.choice : i == ui.help, 0, 0);
    }
    return x >= at && x < at+w && y >= top && y < top+h;
}

static int path_panel(int x, int y, int draw)
{
    int l = ui.left, w = ui.edge-18-l, step = ui.large ? 25 : 12;
    int at = l+w/2, from = ui.caption+(ui.end-ui.caption-3*step-ui.button)/2;
    int top = from+3*step;
    if (draw) {
        center(l, from, w, step, ACCENT, ui.path_title);
        center(l, from+step, w, step, PAPER, "Low memory. Type a full path in File, then press Return.");
        center(l, from+2*step, w, step, MUTED, "Back keeps the original file and results.");
        plate(at-132, top, 124, ui.button, ui.confirm, 1, 0, 0);
        plate(at+8, top, 124, ui.button, "Back", 0, 0, 0);
    }
    if (y >= top && y < top+ui.button) {
        if (x >= at-132 && x < at-8) return ID_PICK;
        if (x >= at+8 && x < at+132) return ID_HELP;
    }
    return -1;
}

static void panel(void)
{
    int tools = ui.layer == TOOLS_VIEW;
    int i, l = ui.left, w = ui.edge-18-l;
    int gap = ui.gap, y = ui.caption+gap;
    int available = ui.end-y-ui.button-2;
    int line = available/5, max = (w-20)/8;
    if (line > (ui.large ? 27 : 14)) line = ui.large ? 27 : 14;
    fill(l, ui.caption, w, ui.end-ui.caption, BASE);
    if (ui.layer == PATH_VIEW) { path_panel(0, 0, 1); return; }
    if (ui.layer == OPTIONS_VIEW) { options(max); return; }
    if (tools) text(l+9, y, ACCENT, "Choose a pattern. Edit it in Search, then Scan.", max);
    for (i = 0; i < (tools ? 8 : 5); ++i) card(i, 0, 0, 1);
    if (!tools) {
        y += ui.button+2;
        if (available >= line*6+2) {
            text(l+10, y+2, ACCENT, help[ui.help][0], max);
            y += line;
        }
        for (i = 1; i <= 5 && y+ui.glyph <= ui.end; ++i, y += line)
            text(l+10, y+(line-ui.glyph)/2, PAPER, help[ui.help][i], max);
    } else if (ui.end-y >= ui.glyph+4*(ui.button+gap)+ui.glyph+8) {
        y += ui.glyph+4*(ui.button+gap)+6;
        preview(l+9, y, READY, sr_patterns[ui.choice][1], strlen(sr_patterns[ui.choice][1]), max);
        if (ui.end-y >= ui.glyph*2+10)
            text(l+9, y+ui.glyph+8, MUTED, "Use File to save or load your own search preset.", max);
    }
}

static void empty_list(int w)
{
    int l = ui.left, h = ui.detail-ui.list;
    int first = !*sr_path();
    int filtered = *sr_filter() && sr_total();
    int step = ui.large ? 25 : 12;
    int more = h >= 4*step && first && !sr_busy();
    int y = ui.list+(h-(more ? 3 : 2)*step)/2;
    const char *prompt = sr_busy() ? "Scanning file" : first ?
                         ui.has_file ? "File selected" : "Start with a file" :
                         sr_code() ? "Scan incomplete" :
                         filtered ? "No rows match the filter" : "No results";
    const char *hint = sr_busy() ? "Use Pause or Stop" : first ?
                       ui.has_file ? "Choose Links, Text or Regex, then Scan." :
                       "Choose Browse or try the built-in example." :
                       sr_code() ? scan_hint() :
                       filtered ? "Clear shows the stored rows" :
                       "Check the encoding or try a different search.";
    if (first_steps(0, 0, 1) >= 0) return;
    center(l, y, w, step, PAPER, prompt);
    center(l, y+step, w, step, MUTED, hint);
    if (more) center(l, y+2*step, w, step, ACCENT,
                     "Use Help for steps, presets and shortcuts.");
}

void view_scroll(void)
{
    int i, l = ui.left, w = ui.edge-l-18;
    if (ui.layer) return;
    fill(l, ui.list, w, ui.detail-ui.list, BASE);
    displayed = sr_count();
    if (displayed) {
        if (colour_ui) fill(l, ui.list, 100, ui.detail-ui.list, PANEL);
        for (i = 0; i < ui.lines && i+ui.first < sr_count(); ++i)
            row(ui.first+i, 0);
    } else empty_list(w);
    present();
}

struct Pane {
    int x, y, w, h, top, start, step, chars, lines, back, next, file;
};

static void pane(struct Pane *p)
{
    int zoom = ui.layer == ZOOM_VIEW;
    int side = ui.side && !zoom;
    int full = zoom || side;
    int more = ui.large ? 21 : 11;
    int end = ui.end;
    p->x = side ? ui.edge+ui.gap : ui.left;
    p->y = zoom ? ui.caption : side ? ui.caption : ui.detail;
    p->w = side ? ui.side : zoom ? ui.edge-ui.left-18 : ui.right-ui.left;
    p->h = end-p->y;
    p->step = more;
    p->top = p->y + (full ? 3 : (p->h%more)/2);
    p->start = p->top+more;
    if (full && p->h >= 6*more+5) p->start += (side && p->h >= 10*more+5 ? 7 : 3)*more;
    p->chars = (p->w-16)/8;
    if (side && p->h >= 312) end -= 3*ui.stride+14;
    p->lines = (end-p->start)/more;
    if (p->lines < 1) p->lines = 1;
    p->next = p->x+p->w-8-24;
    p->back = p->next-28;
    p->file = p->back-76;
}

static void progress(struct Pane *p)
{
    int x = p->x+8, w = p->w-16;
    int y = p->y+(p->h-ui.glyph-6)/2;
    unsigned long at = sr_progress(), total = size_hint;
    int percent, known = total && at <= total && (!sr_packed() || at);
    char label[32];
    if (total > 40000000UL) { at >>= 8; total >>= 8; }
    percent = known ? (int)(at*100/total) : 0;
    if (percent > 99) percent = 99;
    if (known) snprintf(label, sizeof label, "%s  %2d%%", sr_paused() ? "Paused" : "Reading", percent);
    else strcpy(label, sr_paused() ? "Paused" : "Reading");
    text(x, y, ACCENT, label, 19);
    if (*sr_current()) preview(x+120, y, MUTED, sr_current(), strlen(sr_current()), (w-120)/8);
    y += ui.glyph+3;
    fill(x, y, w, 3, colour_ui ? BAND : MUTED);
    if (!colour_ui && pen[MUTED] == pen[SELECT]) fill(x+1, y+1, w-2, 1, BASE);
    fill(x, y, w*percent/100, 3, colour_ui ? ACCENT : SELECT);
}

static void welcome(struct Pane *p)
{
    int x = p->x+8, n = p->chars, y = p->top;
    int step = p->step;
    if (ui.side && p->h >= step*9+2) {
        text(x, y, ACCENT, "Quick start", n);
        text(x, y+step*2, PAPER, "1   Browse for a file", n);
        text(x, y+step*3, MUTED, "    Or use Try example.", n);
        text(x, y+step*5, PAPER, "2   Pick a search", n);
        text(x, y+step*6, MUTED, ui.kind == LINKS_MODE ? "    Links needs no typing." :
             ui.kind == TEXT_MODE ? "    Type a word beside Regex." : "    Try a pattern from Presets.", n);
        text(x, y+step*8, PAPER, "3   Scan and select a row", n);
        if (p->h > step*10+4) text(x, y+step*9, MUTED, "    Details appear here.", n);
        if (p->h > step*13+4) {
            text(x, y+step*11, ACCENT, "More options", n);
            text(x, y+step*12, PAPER, "Hold the right mouse button.", n);
        }
        if (p->h > step*19+4) {
            fill(x, y+step*14, p->w-16, 1, EDGE);
            text(x, y+step*15, ACCENT, "Local files", n);
            text(x, y+step*16, PAPER, "Auto opens ZIP, LhA, ADF and DMS.", n);
            text(x, y+step*17, MUTED, "Use Raw to read original bytes.", n);
            text(x, y+step*18, MUTED, "Encoding has PETSCII and UTF-16.", n);
        }
    } else {
        const char *help = ui.kind == LINKS_MODE ? "Links   Find web addresses without typing a search." :
                           ui.kind == TEXT_MODE ? "Text    Enter a word or phrase to the right of Regex." :
                           "Regex   Choose Presets or type a pattern like Leaf-[0-9]+.";
        text(x, y, ACCENT, help, n);
        text(x, y+step, MUTED, "Auto opens archives. Raw looks at their original bytes.", n);
        if (p->h >= 3*step)
            text(x, y+2*step, MUTED, "Click the encoding to change ASCII, PETSCII or UTF-16.", n);
    }
}

static void navigation(void)
{
    int from = ui.box[ID_DETAIL].x+ui.box[ID_DETAIL].w;
    int w = ui.box[ID_ORDER].x-from;
    char s[32];
    if (ui.compact || w <= 96) return;
    fill(from, ui.nav, w, ui.button, PANEL);
    if (ui.selected < 0) return;
    snprintf(s, sizeof s, "%d / %d", ui.selected+1, sr_count());
    if (w > 12+8*(int)strlen(s)) center(from, ui.nav, w, ui.button, MUTED, s);
}

static int tools(int x, int y, int draw)
{
    static const char *names[] = {"Copy value","Copy file","Copy offset","Filter value","Filter file","All hits"};
    static const int ids[] = {COPY,ID_COPYFILE,ID_COPYBYTE,ID_FILTERHIT,ID_FILTERFILE,ID_ALL};
    int left = ui.edge+ui.gap, span = ui.side, h = ui.end-ui.caption;
    int w = (span-16-ui.gap)/2, top = ui.end-3*ui.stride;
    int i, zoom = ui.layer == ZOOM_VIEW;
    if (!span || ui.selected < 0 || (ui.layer && !zoom)) return -1;
    if (zoom && draw) {
        int n = (span-16)/8;
        char line[64];
        fill(left, ui.caption, span, h, PANEL);
        fill(left, ui.caption, span, 1, EDGE);
        text(left+8, ui.caption+6, ACCENT, "Selected hit", n);
        snprintf(line, sizeof line, "Row %d / %d", ui.selected+1, sr_count());
        text(left+8, ui.caption+32, PAPER, line, n);
        preview(left+8, ui.caption+55, MUTED, sr_origin(ui.selected), strlen(sr_origin(ui.selected)), n);
        text(left+8, ui.caption+78, PAPER, "Use Up and Down to change rows.", n);
        text(left+8, ui.caption+101, MUTED, "Esc returns to the list.", n);
    }
    if (h < 312) return -1;
    if (draw) fill(left+8, top-9, span-16, 1, EDGE);
    for (i = 0; i < 6; ++i) {
        int l = left+8+(i&1)*(w+ui.gap), t = top+(i/2)*ui.stride;
        if (draw) plate(l, t, w, ui.button, names[i], 0, 0, 0);
        if (x >= l && x < l+w && y >= t && y < t+ui.button) return ids[i];
    }
    return -1;
}

static void detail(void)
{
    int i, x, y, step, n, len, extra, space, side;
    const char *s;
    struct Pane p;
    char line[116];
    unsigned long at;
    page_count = 0;
    navigation();
    if (ui.layer) {
        fill(ui.edge-18, ui.caption, 18, ui.list-ui.caption, BASE);
        fill(ui.edge-18, ui.detail, 18, ui.end-ui.detail, PANEL);
    }
    if (ui.layer && ui.layer != ZOOM_VIEW) {
        panel();
        if (ui.side) {
            pane(&p);
            fill(p.x, p.y, p.w, p.h, PANEL);
            welcome(&p);
        }
        return;
    }
    pane(&p);
    fill(p.x, p.y, p.w, p.h, PANEL);
    fill(p.x, p.y, p.w, 1, EDGE);
    if (sr_busy()) { progress(&p); return; }
    if (ui.selected < 0) { welcome(&p); return; }
    x = p.x+8;
    y = p.top;
    step = p.step;
    side = ui.side && ui.layer != ZOOM_VIEW;
    s = ui.info ? sr_origin(ui.selected) : sr_row(ui.selected);
    len = ui.info ? (int)strlen(s) : sr_length(ui.selected);
    at = sr_offset(ui.selected);
    n = p.chars;
    page_count = len ? (len-1)/(n*p.lines)+1 : 1;
    if (ui.page < 0) ui.page = ui.mark > 0 && !ui.info ? ui.mark/(n*p.lines) : 0;
    if (ui.page >= page_count) ui.page = page_count-1;
    extra = (p.start-y)/step-1;
    space = p.x+p.w-8;
    if (page_count > 1) {
        plate(p.next, y, 24, step-1, ">", 0, ui.page == page_count-1, 0);
        plate(p.back, y, 24, step-1, "<", 0, ui.page == 0, 0);
        space = p.back-4;
    }
    i = page_count > 1 ? p.file : p.next-48;
    plate(i, y, 72, step-1, ui.info ? "Value" : "File", ui.info, 0, 0);
    space = i-x-4;
    if (side && extra >= 7) {
        snprintf(line, sizeof line, "Row %d / %d", ui.selected+1, sr_count());
        text(x, y+1, ACCENT, line, space/8);
        preview(x, y+step+2, PAPER, sr_path(), strlen(sr_path()), n);
        if (sr_number(ui.selected)) {
            snprintf(line, sizeof line, "#%d  %s", sr_number(ui.selected), sr_member(ui.selected));
            preview(x, y+2*step+2, MUTED, line, strlen(line), n);
        } else {
            preview(x, y+2*step+2, MUTED, heading, strlen(heading), n);
        }
        snprintf(line, sizeof line, "Byte %lu  $%08lX", at, at);
        text(x, y+3*step+2, PAPER, line, n);
        snprintf(line, sizeof line, "%d bytes   Count %d", sr_length(ui.selected), sr_copies(ui.selected));
        text(x, y+4*step+2, PAPER, line, n);
        if (*searched) preview(x, y+5*step+2, MUTED, searched, strlen(searched), n);
        fill(p.x+8, y+6*step, p.w-16, 1, EDGE);
        snprintf(line, sizeof line, "%s   %d/%d", ui.info ? "File" : "Value", ui.page+1, page_count);
        text(x, y+6*step+6, ACCENT, line, n);
    } else {
        if (extra) {
            snprintf(line, sizeof line, "Row %d/%d  Byte %lu  $%08lX  %d B",
                     ui.selected+1, sr_count(), at, at, sr_length(ui.selected));
            preview(x, y+step+1, MUTED, sr_path(), strlen(sr_path()), n);
            snprintf(line+76, 40, "Count %d   Page %d/%d", sr_copies(ui.selected), ui.page+1, page_count);
            text(x, y+step*2+1, PAPER, line+76, n);
        } else if (page_count > 1)
            snprintf(line, sizeof line, "Row %d  Byte %lu  %d B   Page %d/%d",
                     ui.selected+1, at, sr_length(ui.selected), ui.page+1, page_count);
        else if (ui.info && sr_number(ui.selected))
            snprintf(line, sizeof line, "Member #%d   Row %d   Byte %lu", sr_number(ui.selected), ui.selected+1, at);
        else snprintf(line, sizeof line, "Row %d/%d   Byte %lu   $%08lX   %d B",
                      ui.selected+1, sr_count(), at, at, sr_length(ui.selected));
        text(x, y+1, ACCENT, line, space/8);
    }
    tools(0, 0, 1);
    if (side && ui.example && p.lines >= 9 && len <= n*2 && !ui.info) {
        int base = ui.end-3*ui.stride-6*step;
        text(x, base, ACCENT, "Explore the example", n);
        text(x, base+step, PAPER, "Unique counts repeated values.", n);
        text(x, base+step*2, MUTED, "Try park in Filter, then Apply.", n);
        text(x, base+step*3, PAPER, "Choose All hits to start over.", n);
        text(x, base+step*4, MUTED, "Presets > Example flowers > Scan", n);
    }
    for (i = 0; i < p.lines; ++i) {
        int offset = (ui.page*p.lines+i)*n;
        if (offset >= len) break;
        y = p.start+step*i+1;
        text(x, y, PAPER, s+offset, n);
        if (!ui.info) highlight(x, y, s, offset, n, ui.mark, 0);
    }
}

void view_more(int move)
{
    if (ui.selected < 0 || !page_count || sr_busy()) return;
    if (!move) {
        ui.info ^= 1;
        ui.page = -1;
    } else if (move == -2) ui.page = 0;
    else if (move == 2) ui.page = page_count-1;
    else {
        if (ui.page+move < 0 || ui.page+move >= page_count) return;
        ui.page += move;
    }
    view_choice(ui.selected);
}

int view_hit(int x, int y)
{
    struct Pane p;
    int i;
    if (ui.layer == PATH_VIEW) return path_panel(x, y, 0);
    if (!ui.layer && !*sr_path()) {
        i = first_steps(x, y, 0);
        if (i > 0) return i;
    }
    if (ui.layer == OPTIONS_VIEW) {
        for (i = 0; i < view_options(ui.option); ++i) {
            if (!option_box(i, x, y, 0)) continue;
            ui.cursor = i;
            return ID_PICK;
        }
        return -1;
    }
    if (ui.layer == HELP_VIEW || ui.layer == TOOLS_VIEW) {
        int tools = ui.layer == TOOLS_VIEW;
        for (i = 0; i < (tools ? 8 : 5); ++i)
            if (card(i, x, y, 0)) return (tools ? ID_PATTERN : ID_HELP1)+i;
        return -1;
    }
    if (!page_count) return -1;
    i = tools(x, y, 0);
    if (i >= 0) return i;
    pane(&p);
    if (y < p.top || y >= p.top+p.step) return -1;
    if (page_count > 1) {
        if (x >= p.next && x < p.next+24) return ID_FORWARD;
        if (x >= p.back && x < p.back+24) return ID_BACK;
    }
    i = page_count > 1 ? p.file : p.next-48;
    return x >= i && x < i+72 ? ID_MEMBER : -1;
}

static void footer(void)
{
    int h = ui.bottom-ui.foot, l = ui.left, w = ui.right-l;
    int y = ui.foot+(h-ui.glyph)/2;
    const char *s = sr_status();
    int n = strlen(s), space = (w-24)/8-n;
    int len = strlen(note);
    if (len > space) len = space;
    fill(l, ui.foot, w, h, BAND);
    if (used_k != (sr_used()+1023)>>10) memory();
    text(l+8, y, acquired ? PAPER : ACTIVE, s, n);
    text(ui.right-8-8*len, y, band_text(), note, len);
}

void view_message(const char *s)
{
    snprintf(note, sizeof note, "%s", s);
    footer();
    present();
}

void view_choice(int previous)
{
    if (!ui.layer && previous != ui.selected) {
        if (previous >= 0) row(previous, 1);
        row(ui.selected, 1);
    }
    detail();
    view_message(sr_paused() ? "Resume or Stop" : sr_busy() ? "Space  Pause   Esc  Stop" :
                 ui.layer == PATH_VIEW ? "Enter a path in File" :
                 ui.layer ? "Esc  Back to list" :
                 sr_code() ? scan_hint() :
                 ui.selected >= 0 ? page_count > 1 ? "[ ]  Pages    Y  Copy" :
                 "Double-click for details" : !*sr_path() ? "Right mouse button for menus" : "");
}

void view_start(void)
{
    size_hint = sr_busy() ? sr_file_size() : 0;
    used_k = ~0UL;
    last_position = last_progress = 0;
    ui.layer = LIST_VIEW;
    strcpy(searched, sr_find());
    if (!*sr_path()) strcpy(heading, "MATCH");
    else snprintf(heading, sizeof heading, "%s  /  %s", sr_regex() ? "REGEX" : *sr_find() ? "TEXT" : "LINKS", sr_mode());
}

void view_tick(void)
{
    int i;
    if (displayed != sr_count()) {
        caption();
        if (!displayed) view_scroll();
        else {
            for (i = displayed; i < sr_count() && i < ui.lines; ++i) row(i, 0);
            displayed = sr_count();
        }
        present();
    }
    if (last_position == sr_position() && last_progress == sr_progress()) return;
    last_position = sr_position();
    last_progress = sr_progress();
    detail();
    footer();
    present();
}

void view_results(void)
{
    if (!ui.layer) {
        caption();
        view_scroll();
    }
    view_choice(ui.selected);
}

void view_refresh(void)
{
    banner();
    repaint = 1;
    view_tools();
    repaint = 0;
    if (!ui.layer) {
        caption();
        view_scroll();
    }
    if (ui.side) fill(ui.edge, ui.caption, ui.gap, ui.end-ui.caption, BASE);
    fill(ui.left, ui.end, ui.right-ui.left, ui.nav-ui.end, PANEL);
    detail();
    footer();
    present();
}

#ifdef SR_CLASSIC
static int clip_open(void)
{
    if (channel) return 1;
    channel = CreateMsgPort();
    if (!channel) return 0;
    memset(&clip, 0, sizeof clip);
    clip.io_Message.mn_ReplyPort = channel;
    clip.io_Message.mn_Length = sizeof clip;
    if (!OpenDevice((STRPTR)"clipboard.device", 0, (struct IORequest *)&clip, 0))
        return 1;
    DeleteMsgPort(channel);
    channel = NULL;
    return 0;
}

int view_copy(const char *s)
{
    ULONG n = 0, bytes, *chunk;
    int i, ok;
    if (s) n = strlen(s);
    else {
        for (i = 0; i < sr_count(); ++i) n += sr_length(i)+1;
        if (!n) return 0;
    }
    bytes = 20+n+(n&1);
    if (!clip_open() || AvailMem(MEMF_PUBLIC) < 16384+bytes*2) return 0;
    chunk = AllocVec(bytes, MEMF_PUBLIC);
    if (!chunk) return 0;
    chunk[0] = MAKE_ID('F','O','R','M');
    chunk[1] = bytes-8;
    chunk[2] = MAKE_ID('F','T','X','T');
    chunk[3] = MAKE_ID('C','H','R','S');
    chunk[4] = n;
    if (s) memcpy(chunk+5, s, bytes-20);
    else {
        char *p = (char *)(chunk+5);
        for (i = 0; i < sr_count(); ++i) {
            int k = sr_length(i);
            memcpy(p, sr_row(i), k);
            p += k;
            *p++ = '\n';
        }
        if (n&1) *p = 0;
    }
    clip.io_Offset = clip.io_ClipID = 0;
    clip.io_Command = CMD_WRITE;
    clip.io_Data = (STRPTR)chunk;
    clip.io_Length = bytes;
    ok = !DoIO((struct IORequest *)&clip) && clip.io_Actual == bytes;
    if (ok) {
        clip.io_Command = CMD_UPDATE;
        ok = !DoIO((struct IORequest *)&clip);
    }
    FreeVec(chunk);
    return ok;
}
#else
static int clip_open(void)
{
    if (!IFFParseBase) {
        IFFParseBase = OpenLibrary((STRPTR)"iffparse.library", 37);
        if (!IFFParseBase) return 0;
#ifdef __amigaos4__
        IIFFParse = (void *)GetInterface(IFFParseBase, "main", 1, NULL);
        if (!IIFFParse) {
            CloseLibrary(IFFParseBase);
            IFFParseBase = NULL;
            return 0;
        }
#endif
    }
    if (!clipboard) clipboard = OpenClipboard(0);
    return clipboard != NULL;
}

int view_copy(const char *s)
{
    struct IFFHandle *iff;
    LONG len = strlen(s);
    int ok = 0;
    if (!clip_open() || !(iff = AllocIFF())) return 0;
    iff->iff_Stream = (ULONG)clipboard;
    InitIFFasClip(iff);
    if (!OpenIFF(iff, IFFF_WRITE)) {
        if (!PushChunk(iff, MAKE_ID('F','T','X','T'), ID_FORM, 12+len+(len & 1))) {
            if (!PushChunk(iff, 0, MAKE_ID('C','H','R','S'), len)) {
                ok = WriteChunkBytes(iff, s, len) == len;
                if (PopChunk(iff)) ok = 0;
            }
            if (PopChunk(iff)) ok = 0;
        }
        CloseIFF(iff);
        if (clipboard->cbh_Req.io_Error) ok = 0;
    }
    FreeIFF(iff);
    return ok;
}
#endif
