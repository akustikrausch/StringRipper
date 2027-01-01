static void place(int id, int x, int y, int w)
{
    struct Box *b = ui.box+id;
    b->x = x;
    b->y = y;
    b->w = w;
    b->h = ui.button;
}

static int tail(int id, int x, int y, int w)
{
    place(id, x-w, y, w);
    return x-w-ui.gap;
}

static int view_layout(int *width, int *height, int left, int top, int right, int bottom)
{
    int w = *width, h = *height;
    int wide, x, r, y, g, i, start, span, low, big, tight, pad;
    if (w >= 920) w -= 48;
    if (w > 1232) w = 1232;
    if (h >= 540) h -= 56;
    else if (h >= 400) h -= 16;
    if (h > 798) h = 798;
    *width = w;
    *height = h;
    low = h < 224;
    big = h >= 352;
    tight = big && h < 416;
    pad = big ? 9 : low ? 4 : 6;
    ui.compact = low;
    ui.large = big;
    ui.gap = g = w >= 900 ? 7 : 4;
    ui.glyph = big ? 15 : 8;
    ui.button = big ? (tight ? 23 : 27) : 15;
    ui.left = left + pad;
    ui.right = w - right - pad;
    span = ui.right-ui.left;
    if (span < 572) return 0;
    ui.wide = wide = span >= 886;
    ui.head = top + 5;
    ui.fields = ui.head + (big ? (tight ? 34 : 44) : low ? 20 : 25);
    ui.stride = ui.button+(big ? (tight ? 4 : 7) : low ? 3 : 5);
    ui.caption = ui.fields + 3*ui.stride;
    ui.list = ui.caption + (big ? 26 : low ? 12 : 14);
    ui.bottom = h-bottom-pad;
    ui.foot = ui.bottom-(big ? 26 : 13);
    ui.nav = low ? ui.foot : ui.foot-ui.stride;
    ui.end = ui.nav-(low ? 0 : g);
    ui.side = big && span >= 920 && h >= 452 ? ((span*30/100)+7)&~7 : 0;
    ui.edge = ui.right-ui.side-(ui.side ? g : 0);
    ui.detail = ui.end-(ui.side ? 0 : big ? (h >= 430 ? 76 : 50) : low ? 24 : 32);
    ui.step = big ? 22 : low ? 10 : 11;
    ui.lines = (ui.detail-ui.list)/ui.step;
    if (ui.lines < 2) return 0;

    y = ui.head+(ui.fields-ui.head-ui.button)/2-1;
    r = tail(ID_HELP, ui.right, y, wide ? 76 : 52);
    tail(ID_SAMPLE, r, y, wide ? 118 : 76);

    start = ui.left+(wide ? 92 : 72);
    y = ui.fields;
    r = tail(CANCEL, ui.right, y, wide ? 72 : 46);
    r = tail(ID_PAUSE, r, y, wide ? 88 : 62);
    r = tail(SCAN, r, y, wide ? 100 : 56);
    r = tail(FORMAT, r, y, wide ? 130 : 70);
    r = tail(BROWSE, r, y, wide ? 100 : 74);
    place(SOURCE, start, y, r-start);

    y += ui.stride;
    x = start;
    for (i = 0; i < 3; ++i) {
        int b = wide ? 72 : i == 1 ? 46 : 54;
        place(i == 2 ? RX : i == 1 ? ID_TEXT : ID_LINKS, x, y, b);
        x += b+2;
    }
    x += g-2;
    r = tail(CASE, ui.right, y, wide ? 116 : 58);
    r = tail(MODE, r, y, wide ? 164 : 92);
    r = tail(ID_PRESET, r, y, wide ? 102 : 74);
    place(FIND, x, y, r-x);

    y += ui.stride;
    x = start;
    place(ID_SCOPE, x, y, wide ? 112 : 68);
    x += ui.box[ID_SCOPE].w+g;
    r = tail(EXPORT, ui.right, y, wide ? 116 : 68);
    r = tail(COPY, r, y, wide ? 104 : 50);
    r = tail(ID_UNIQUE, r, y, wide ? 96 : 72);
    r = tail(RESET, r, y, wide ? 76 : 56);
    r = tail(APPLY, r, y, wide ? 80 : 56);
    place(FILTER, x, y, r-x);
    if (!low) {
        x = ui.left;
        y = ui.nav;
        for (i = ID_FIRST; i <= ID_LAST; ++i) {
            int b = wide ? 62 : 34;
            place(i, x, y, b);
            x += b+g;
        }
        r = tail(ID_SAVEAS, ui.right, y, wide ? 132 : 72);
        r = tail(ID_COPYALL, r, y, wide ? 100 : 78);
        r = tail(ID_NEW, r, y, wide ? 90 : 52);
        r = tail(ID_ORDER, r, y, wide ? 148 : 94);
        place(ID_DETAIL, x, y, wide ? 100 : 80);
        if (x+ui.box[ID_DETAIL].w > r) return 0;
    }
    place(ROWS, ui.edge-18, ui.list, 18);
    ui.box[ROWS].h = ui.detail-ui.list;
    ui.selected = -1;
    ui.mark = -1;
    return ui.box[FIND].w >= 64;
}
