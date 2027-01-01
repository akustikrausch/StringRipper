enum { FOLDER, PARENT, FILES, FILENAME, PREV, MORE, OKAY, BACK, PICKS };
enum { PER_PAGE = 32 };

struct PickItem {
    struct Node node;
    char title[112];
};

struct Picker {
    struct Gadget *g[PICKS], *first;
    struct Window *win;
    struct List files;
    struct PickItem items[PER_PAGE];
    struct PickItem *order[PER_PAGE];
    struct FileInfoBlock *info;
    char folder[SR_PATH+1], path[SR_PATH+1];
    int page, count, more, save;
};

static const char *entry_text(struct Picker *p, int id)
{
    return (char *)((struct StringInfo *)p->g[id]->SpecialInfo)->Buffer;
}

static void field_text(struct Picker *p, int id, const char *s)
{
    GT_SetGadgetAttrs(p->g[id], p->win, NULL, GTST_String, s, TAG_DONE);
}

static int before(const char *a, const char *b)
{
    if (*a != *b) return *a == '>';
    while (*a && toupper((unsigned char)*a) == toupper((unsigned char)*b)) { ++a; ++b; }
    return toupper((unsigned char)*a) < toupper((unsigned char)*b);
}

static int read_drawer(struct Picker *p, const char *name, int page)
{
    BPTR lock = Lock((STRPTR)name, SHARED_LOCK);
    int i, ok = 0;
    struct FileInfoBlock *info = p->info;
    if (!lock) return 0;
    if (Examine(lock, info) && info->fib_DirEntryType > 0 &&
        NameFromLock(lock, (STRPTR)p->path, sizeof p->path)) {
        GT_SetGadgetAttrs(p->g[FILES], p->win, NULL, GTLV_Labels, ~0UL, TAG_DONE);
        strcpy(p->folder, p->path);
        NewList(&p->files);
        p->count = p->more = 0;
        p->page = page;
        for (i = 0; ExNext(lock, info); ++i) {
            struct PickItem *item;
            int k;
            if (i < page*PER_PAGE) continue;
            if (p->count == PER_PAGE) { p->more = 1; break; }
            if (strlen((char *)info->fib_FileName) > sizeof(item->title)-3) continue;
            item = p->items+p->count;
            item->node.ln_Name = (STRPTR)item->title;
            strcpy(item->title, info->fib_DirEntryType > 0 ? "> " : "  ");
            strcat(item->title, (char *)info->fib_FileName);
            k = p->count++;
            while (k && before(item->title, p->order[k-1]->title)) {
                p->order[k] = p->order[k-1];
                --k;
            }
            p->order[k] = item;
        }
        for (i = 0; i < p->count; ++i) AddTail(&p->files, &p->order[i]->node);
        SetWindowTitles(p->win, (STRPTR)dialog_name(), (STRPTR)-1);
        GT_SetGadgetAttrs(p->g[FILES], p->win, NULL, GTLV_Labels, &p->files,
                          GTLV_Top, 0, TAG_DONE);
        GT_SetGadgetAttrs(p->g[PREV], p->win, NULL, GA_Disabled, !page, TAG_DONE);
        GT_SetGadgetAttrs(p->g[MORE], p->win, NULL, GA_Disabled, !p->more, TAG_DONE);
        field_text(p, FOLDER, p->folder);
        field_text(p, FILENAME, "");
        ok = 1;
    }
    UnLock(lock);
    return ok;
}

static int pick_action(struct Picker *p, int id, int code)
{
    int ok = 1;
    const char *file;
    switch (id) {
    case FILES:
        if (code >= 0 && code < p->count) {
            const char *s = p->order[code]->title;
            if (*s != '>') field_text(p, FILENAME, s+2);
            else {
                strcpy(p->path, p->folder);
                ok = AddPart((STRPTR)p->path, (STRPTR)s+2, sizeof p->path) &&
                     read_drawer(p, p->path, 0);
            }
        }
        break;
    case FOLDER:
        if (code == 9) break;
        ok = read_drawer(p, entry_text(p, FOLDER), 0);
        break;
    case PARENT:
        strcpy(p->path, p->folder);
        *PathPart((STRPTR)p->path) = 0;
        ok = read_drawer(p, p->path, 0);
        break;
    case PREV: if (p->page) ok = read_drawer(p, p->folder, p->page-1); break;
    case MORE: if (p->more) ok = read_drawer(p, p->folder, p->page+1); break;
    case FILENAME:
    case OKAY:
        if (id == FILENAME && code == 9) break;
        file = entry_text(p, FILENAME);
        if (!*file) { ok = read_drawer(p, entry_text(p, FOLDER), 0); break; }
        strcpy(p->path, entry_text(p, FOLDER));
        if (AddPart((STRPTR)p->path, (STRPTR)file, sizeof p->path)) return 1;
        ok = 0;
        break;
    case BACK: return -1;
    }
    if (!ok) {
        field_text(p, FOLDER, p->folder);
        SetWindowTitles(p->win, (STRPTR)"Check the drawer or path length", (STRPTR)-1);
    }
    return 0;
}

static int pick_loop(struct Picker *p, int save)
{
    struct NewGadget ng;
    struct Gadget *last;
    struct Screen *scr = win->WScreen;
    ULONG mask;
    int x = scr->WBorLeft+8, y = scr->WBorTop+scr->Font->ta_YSize+7;
    int i, w = 448+2*x, h = y+152+scr->WBorBottom;
    static const struct {
        int kind, x, y, w, h;
        char *label;
    } specs[] = {
        {STRING_KIND, 60, 0, 306, 15, "Drawer"}, {BUTTON_KIND, 374, 0, 74, 15, "Parent"},
        {LISTVIEW_KIND, 0, 20, 448, 84, NULL}, {STRING_KIND, 60, 109, 388, 15, "Name"},
        {BUTTON_KIND, 0, 130, 66, 15, "Prev"}, {BUTTON_KIND, 72, 130, 66, 15, "Next"},
        {BUTTON_KIND, 288, 130, 76, 15, "Open"}, {BUTTON_KIND, 372, 130, 76, 15, "Cancel"}
    };
    p->save = save;
    memset(&ng, 0, sizeof ng);
    ng.ng_TextAttr = &font;
    ng.ng_VisualInfo = visual;
    NewList(&p->files);
    last = CreateContext(&p->first);
    for (i = 0; last && i < PICKS; ++i) {
        struct TagItem tags[3] = { { TAG_DONE, 0 }, { TAG_DONE, 0 }, { TAG_DONE, 0 } };
        ng.ng_LeftEdge = x+specs[i].x;
        ng.ng_TopEdge = y+specs[i].y;
        ng.ng_Width = specs[i].w;
        ng.ng_Height = specs[i].h;
        ng.ng_GadgetID = i;
        ng.ng_GadgetText = (STRPTR)(save && i == OKAY ? "Save" : specs[i].label);
        if (specs[i].kind == STRING_KIND) {
            tags[0].ti_Tag = GTST_MaxChars;
            tags[0].ti_Data = SR_PATH;
        } else if (i == FILES) {
            tags[0].ti_Tag = GTLV_Labels;
            tags[0].ti_Data = (ULONG)&p->files;
        }
        last = p->g[i] = CreateGadgetA(specs[i].kind, last, &ng, tags);
    }
    if (!last || h > scr->Height) return -1;
    p->win = OpenWindowTags(NULL, WA_PubScreen, scr, WA_Left, (scr->Width-w)/2,
             WA_Top, (scr->Height-h)/2, WA_Width, w, WA_Height, h,
             WA_Title, dialog_name(),
             WA_Flags, WFLG_DRAGBAR|WFLG_CLOSEGADGET|WFLG_ACTIVATE|WFLG_SMART_REFRESH,
             WA_IDCMP, LISTVIEWIDCMP|STRINGIDCMP|BUTTONIDCMP|IDCMP_CLOSEWINDOW|
                       IDCMP_REFRESHWINDOW|IDCMP_VANILLAKEY, WA_Gadgets, p->first, TAG_DONE);
    if (!p->win) return -1;
    GT_RefreshWindow(p->win, NULL);
    strcpy(p->path, value(SOURCE));
    *FilePart((STRPTR)p->path) = 0;
    if (!read_drawer(p, p->path, 0)) read_drawer(p, "", 0);
    if (save) field_text(p, FILENAME, suggestion());
    ActivateGadget(p->g[FILENAME], p->win, NULL);
    mask = 1UL<<p->win->UserPort->mp_SigBit;
    if (port) mask |= 1UL<<port->mp_SigBit;
    for (;;) {
        struct IntuiMessage *msg;
        ULONG sig = Wait(mask|SIGBREAKF_CTRL_C);
        if (sig & SIGBREAKF_CTRL_C) return 0;
        if (port && (sig & (1UL<<port->mp_SigBit))) rexx(1);
        while ((msg = GT_GetIMsg(p->win->UserPort))) {
            ULONG event = msg->Class;
            UWORD code = msg->Code;
            int id = event == IDCMP_GADGETUP ? ((struct Gadget *)msg->IAddress)->GadgetID : -1;
            GT_ReplyIMsg(msg);
            if (event == IDCMP_CLOSEWINDOW || (event == IDCMP_VANILLAKEY && code == 27)) return 0;
            if (event == IDCMP_REFRESHWINDOW) {
                GT_BeginRefresh(p->win);
                GT_EndRefresh(p->win, TRUE);
            }
            if (event == IDCMP_VANILLAKEY && code == 13) id = OKAY;
            if (id >= 0) {
                int rc = pick_action(p, id, code);
                if (rc) return rc > 0;
            }
        }
    }
}

static void compact_request(int save)
{
    struct Picker *p = AllocVec(sizeof(*p), MEMF_PUBLIC|MEMF_CLEAR);
    int rc = -1;
    char path[SR_PATH+1];
    if (p) {
        p->info = AllocDosObject(DOS_FIB, NULL);
        if (p->info) {
            rc = pick_loop(p, save);
            FreeDosObject(DOS_FIB, p->info);
        }
        if (rc == 1) strcpy(path, p->path);
        if (p->win) CloseWindow(p->win);
        if (p->first) FreeGadgets(p->first);
        FreeVec(p);
    }
    ActivateWindow(win);
    if (rc < 0) path_entry(save);
    if (rc == 1) submit_path(path);
}
