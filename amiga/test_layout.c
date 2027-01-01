#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "view.h"
#include "layout.h"

struct Layout ui;
static int total;

static int apart(struct Box a, struct Box b)
{
    return a.x+a.w <= b.x || b.x+b.w <= a.x ||
           a.y+a.h <= b.y || b.y+b.h <= a.y;
}

static void check(int width, int height, int font, int border)
{
    int i, j, w = width, h = height;
    memset(&ui, 0, sizeof ui);
    if (!view_layout(&w, &h, border, 3+font, border, border)) {
        fprintf(stderr, "layout %dx%d font %d border %d\n", width, height, font, border);
        assert(0);
    }
    assert(w <= width && h <= height && ui.lines >= 2);
    assert(ui.glyph == (height >= 352 ? 15 : 8));
    assert(!ui.side || (ui.side >= 272 && ui.edge-ui.left >= 600));
    assert(ui.list+ui.lines*ui.step <= ui.detail && ui.step >= ui.glyph);
    assert(ui.side || ui.detail+2*(ui.large ? 21 : 11) <= ui.end);
    assert(ui.box[FIND].w >= 64 && ui.box[FILTER].w >= 64);
    assert(ui.box[SOURCE].w >= 100);
    assert(ui.end-ui.caption-ui.gap >= ui.glyph+3+4*(ui.glyph+4));
    for (i = 0; i < NUM_GADGETS; ++i) {
        struct Box b = ui.box[i];
        if (ui.compact && i >= ID_FIRST && i < ROWS) {
            assert(!b.w);
            continue;
        }
        assert(b.x >= ui.left && b.x+b.w <= ui.right && b.w >= 16);
        assert(b.y >= ui.head && b.y+b.h <= ui.foot && b.h >= ui.glyph);
        for (j = 0; j < i; ++j)
            assert(!ui.box[j].w || apart(b, ui.box[j]));
    }
    ++total;
}

int main(void)
{
    int w, h;
    static const int heights[] = {200,224,256,320,352,400,480,512,600,768,1080};
    for (w = 640; w <= 1280; ++w)
        for (h = 0; h < (int)(sizeof heights/sizeof *heights); ++h)
            check(w, heights[h], 8, 4);
    for (h = 200; h <= 960; ++h) {
        check(640, h, 8, 2);
        check(1024, h, 8, 4);
        if (h >= 400) check(1920, h, 16, 8);
    }
    assert(ui.side && ui.large);
    printf("%d Workbench layouts passed\n", total);
    return 0;
}
