/* SPDX-License-Identifier: GPL-2.0-or-later */
/* SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com> */

/* The stereo policy without Qt: every mark of the set, the video packing in its order of precedence, the user's
 * correction, full or half views and the shape rules, checked against what RFC 9559, Table D-8 and the edition say
 * (H.264 V15, 08/2024 numbers that table D-8; V16, 06/2026 D-9). */

#define _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 200809L
#include "stereo-policy.h"

#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;

/* what yt3d:enable=true without an arrangement means, and with yt3d:swap=true (docs/yt3d.md) */
#define GENERIC_TRUE_ORDER STEREO_POLICY_RIGHT_FIRST
#define GENERIC_TRUE_SWAPPED_ORDER STEREO_POLICY_LEFT_FIRST

#define CHECK(condition)                                                                                                                             \
    do {                                                                                                                                             \
        if (!(condition)) {                                                                                                                          \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                                                                     \
            ++failures;                                                                                                                              \
        }                                                                                                                                            \
    } while (0)

static void marks(void)
{
    static const struct {
        const char *name;
        int layout;
    } packings[] = {
        { "sideBySide", STEREO_POLICY_LAYOUT_SIDE_BY_SIDE },
        { "sideBySideQuincunx", STEREO_POLICY_LAYOUT_SIDE_BY_SIDE_QUINCUNX },
        { "topBottom", STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM },
        { "checkerboard", STEREO_POLICY_LAYOUT_CHECKERBOARD },
        { "rowInterleaved", STEREO_POLICY_LAYOUT_ROWS },
        { "columnInterleaved", STEREO_POLICY_LAYOUT_COLUMNS },
        { "frameSequential", STEREO_POLICY_LAYOUT_FRAME_SEQUENTIAL },
        { "blockLaced", STEREO_POLICY_LAYOUT_BLOCK_LACED },
        { "multiView", STEREO_POLICY_LAYOUT_MULTI_VIEW },
    };
    int layout, order, anaglyph;
    for (size_t i = 0; i < sizeof(packings) / sizeof(packings[0]); ++i) {
        char value[64];
        snprintf(value, sizeof(value), "%sLeftFirst", packings[i].name);
        CHECK(stereo_policy_read_mark(value, &layout, &order, &anaglyph) == 1);
        CHECK(layout == packings[i].layout && order == STEREO_POLICY_LEFT_FIRST && anaglyph == STEREO_POLICY_ANAGLYPH_NONE);
        snprintf(value, sizeof(value), "%sRightFirst", packings[i].name);
        CHECK(stereo_policy_read_mark(value, &layout, &order, &anaglyph) == 1);
        CHECK(layout == packings[i].layout && order == STEREO_POLICY_RIGHT_FIRST && anaglyph == STEREO_POLICY_ANAGLYPH_NONE);
    }
    CHECK(stereo_policy_read_mark("mono", &layout, &order, &anaglyph) == 1);
    CHECK(layout == STEREO_POLICY_LAYOUT_NONE && anaglyph == STEREO_POLICY_ANAGLYPH_NONE);
    CHECK(stereo_policy_read_mark("anaglyphCyanRed", &layout, &order, &anaglyph) == 1);
    CHECK(layout == STEREO_POLICY_LAYOUT_NONE && order == STEREO_POLICY_LEFT_FIRST && anaglyph == STEREO_POLICY_ANAGLYPH_RED_CYAN);
    CHECK(stereo_policy_read_mark("anaglyphGreenMagenta", &layout, &order, &anaglyph) == 1);
    CHECK(order == STEREO_POLICY_LEFT_FIRST && anaglyph == STEREO_POLICY_ANAGLYPH_GREEN_MAGENTA);
    CHECK(stereo_policy_read_mark("anaglyphRedLeft", &layout, &order, &anaglyph) == 1);
    CHECK(order == STEREO_POLICY_LEFT_FIRST && anaglyph == STEREO_POLICY_ANAGLYPH_RED_CYAN);
    CHECK(stereo_policy_read_mark("anaglyphRedRight", &layout, &order, &anaglyph) == 1);
    CHECK(order == STEREO_POLICY_RIGHT_FIRST && anaglyph == STEREO_POLICY_ANAGLYPH_RED_CYAN);
    /* outside the set: one picture */
    const char *unknown[]
        = { "", "sideBySide", "sideBySideLeft", "SideBySideLeftFirst", "topBottomleftFirst", "anaglyphCyan", "quincunx", "sideBySideLeftFirstX" };
    for (size_t i = 0; i < sizeof(unknown) / sizeof(unknown[0]); ++i) {
        CHECK(stereo_policy_read_mark(unknown[i], &layout, &order, &anaglyph) == 0);
        CHECK(layout == STEREO_POLICY_LAYOUT_NONE && order == STEREO_POLICY_LEFT_FIRST && anaglyph == STEREO_POLICY_ANAGLYPH_NONE);
    }
    CHECK(stereo_policy_read_mark(NULL, &layout, &order, &anaglyph) == -1);
    CHECK(stereo_policy_read_mark("topBottomLeftFirst", NULL, NULL, NULL) == 1);
}

static void videoLayout(void)
{
    int layout, order, source;
    /* the user's explicit choice first, a packing or not 3D, over a mark that is wrong */
    CHECK(stereo_policy_video_layout(1920, 1080, "sideBySideRightFirst", STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM, 0, 0, &layout, &order, &source) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM && order == STEREO_POLICY_LEFT_FIRST && source == STEREO_POLICY_SOURCE_USER);
    CHECK(stereo_policy_video_layout(3840, 1080, "sideBySideLeftFirst", STEREO_POLICY_USER_FORCE_2D, 0, 0, &layout, &order, &source) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_NONE && source == STEREO_POLICY_SOURCE_USER);
    CHECK(stereo_policy_video_layout(3840, 1080, NULL, STEREO_POLICY_USER_FORCE_2D, 0, 1, &layout, &order, &source) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_NONE && order == STEREO_POLICY_LEFT_FIRST && source == STEREO_POLICY_SOURCE_USER);
    /* then the stream's own mark, whatever the shape */
    CHECK(stereo_policy_video_layout(1920, 1080, "sideBySideRightFirst", 0, 0, 0, &layout, &order, &source) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_SIDE_BY_SIDE && order == STEREO_POLICY_RIGHT_FIRST && source == STEREO_POLICY_SOURCE_FILE_MARK);
    CHECK(stereo_policy_video_layout(3840, 1080, "mono", 0, 0, 0, &layout, &order, &source) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_NONE && source == STEREO_POLICY_SOURCE_FILE_MARK);
    CHECK(stereo_policy_video_layout(3840, 1080, "anaglyphCyanRed", 0, 0, 0, &layout, &order, &source) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_NONE && source == STEREO_POLICY_SOURCE_FILE_MARK);
    CHECK(stereo_policy_video_layout(1920, 1080, "frameSequentialLeftFirst", 0, 0, 0, &layout, &order, &source) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_FRAME_SEQUENTIAL && source == STEREO_POLICY_SOURCE_FILE_MARK);
    /* the user's choice covers what the shape no longer guesses */
    CHECK(stereo_policy_video_layout(1920, 800, NULL, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM, STEREO_POLICY_RIGHT_FIRST, 0, &layout, &order, &source)
        == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM && order == STEREO_POLICY_RIGHT_FIRST && source == STEREO_POLICY_SOURCE_USER);
    /* then the shape: three times as wide as high */
    CHECK(stereo_policy_video_layout(3840, 1080, "", 0, 0, 0, &layout, &order, &source) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_SIDE_BY_SIDE && order == STEREO_POLICY_LEFT_FIRST && source == STEREO_POLICY_SOURCE_SHAPE);
    CHECK(stereo_policy_video_layout(2999, 1000, NULL, 0, 0, 0, &layout, &order, &source) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_NONE && source == STEREO_POLICY_SOURCE_NONE);
    CHECK(stereo_policy_video_layout(1080, 1920, NULL, 0, 0, 0, &layout, &order, &source) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_NONE);
    /* the user's correction reverses the order over the mark, the choice and the shape */
    CHECK(stereo_policy_video_layout(1920, 1080, "sideBySideRightFirst", 0, 0, 1, &layout, &order, &source) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_SIDE_BY_SIDE && order == STEREO_POLICY_LEFT_FIRST && source == STEREO_POLICY_SOURCE_FILE_MARK);
    CHECK(stereo_policy_video_layout(1920, 1080, "topBottomLeftFirst", 0, 0, 1, &layout, &order, &source) == 0);
    CHECK(order == STEREO_POLICY_RIGHT_FIRST);
    CHECK(stereo_policy_video_layout(1920, 800, NULL, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, STEREO_POLICY_LEFT_FIRST, 1, &layout, &order, &source) == 0);
    CHECK(order == STEREO_POLICY_RIGHT_FIRST && source == STEREO_POLICY_SOURCE_USER);
    CHECK(stereo_policy_video_layout(3840, 1080, NULL, 0, 0, 1, &layout, &order, &source) == 0);
    CHECK(order == STEREO_POLICY_RIGHT_FIRST && source == STEREO_POLICY_SOURCE_SHAPE);
    CHECK(stereo_policy_video_layout(3840, 1080, "mono", 0, 0, 1, &layout, &order, &source) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_NONE && order == STEREO_POLICY_LEFT_FIRST);
    /* bad arguments */
    CHECK(stereo_policy_video_layout(0, 1080, NULL, 0, 0, 0, &layout, &order, &source) == -1);
    CHECK(stereo_policy_video_layout(1920, 1080, NULL, 0, 0, 0, NULL, &order, &source) == -1);
    CHECK(stereo_policy_video_layout(1920, 1080, NULL, 42, 0, 0, &layout, &order, &source) == -1);
    CHECK(stereo_policy_video_layout(1920, 1080, NULL, -2, 0, 0, &layout, &order, &source) == -1);
}

static void videoViewsTable(void)
{
    char line[512];
    int rows = 0;
    FILE *file = fopen(VECTORS_DIR "/video-views.tsv", "r");
    CHECK(file != NULL);
    while (file && fgets(line, sizeof(line), file)) {
        if (line[0] == '#' || line[0] == '\n')
            continue;
        char *name = strtok(line, "\t");
        int v[10];
        int i = 0;
        for (char *field = strtok(NULL, "\t\n"); field && i < 10; field = strtok(NULL, "\t\n"))
            v[i++] = atoi(field);
        CHECK(name != NULL && i == 10);
        int by = -1;
        const int full = stereo_policy_video_views(v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[0], &by);
        if (full != v[8] || (full >= 0 && by != v[9]))
            fprintf(stderr, "vector '%s': got %d decided by %d, expected %d decided by %d\n", name, full, by, v[8], v[9]);
        CHECK(full == v[8]);
        if (full >= 0)
            CHECK(by == v[9]);
        rows++;
    }
    if (file)
        fclose(file);
    CHECK(rows >= 20);
}

static void matroskaOnePlane(void)
{
    /* One plane only when a view of the whole frame could not be a whole picture */
    CHECK(stereo_policy_matroska_one_plane(1920, 1080, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE) == 1);  /* 960x1080, a squeezed half */
    CHECK(stereo_policy_matroska_one_plane(1280, 720, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE) == 1);   /* a 16:9 plane */
    CHECK(stereo_policy_matroska_one_plane(2560, 720, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE) == 0);   /* two 16:9 views */
    CHECK(stereo_policy_matroska_one_plane(1707, 480, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE) == 0);
    CHECK(stereo_policy_matroska_one_plane(32, 9, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE) == 0);       /* DisplayUnit 3 */
    CHECK(stereo_policy_matroska_one_plane(8, 3, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE) == 0);        /* a 4:3 view is whole */
    CHECK(stereo_policy_matroska_one_plane(799, 300, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE) == 1);
    CHECK(stereo_policy_matroska_one_plane(1920, 1080, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM) == 1); /* 1920x540, a squeezed half */
    CHECK(stereo_policy_matroska_one_plane(1280, 1440, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM) == 0); /* two 16:9 views */
    CHECK(stereo_policy_matroska_one_plane(854, 960, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM) == 0);
    CHECK(stereo_policy_matroska_one_plane(4, 3, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM) == 1);       /* an 8:3 view is a half */
    CHECK(stereo_policy_matroska_one_plane(399, 300, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM) == 0);
    CHECK(stereo_policy_matroska_one_plane(1920, 1080, STEREO_POLICY_LAYOUT_DEPTH_SIDE_BY_SIDE) == 1);
    CHECK(stereo_policy_matroska_one_plane(1920, 1080, STEREO_POLICY_LAYOUT_ROWS) == -1);
    CHECK(stereo_policy_matroska_one_plane(0, 1080, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE) == -1);
}

static void matroskaPlane(void)
{
    int w, h;
    /* FFmpeg: mkvmerge's 3840x1080 side by side with a 1920x1080 plane has a ratio of 1:1, with a 3840x1080 plane 2:1 */
    CHECK(stereo_policy_matroska_plane(3840, 1080, 1, 1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, &w, &h) == 0 && w == 1920 && h == 1080);
    CHECK(stereo_policy_matroska_plane(3840, 1080, 2, 1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, &w, &h) == 0 && w == 3840 && h == 1080);
    CHECK(stereo_policy_matroska_plane(1920, 1080, 2, 1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, &w, &h) == 0 && w == 1920 && h == 1080);
    CHECK(stereo_policy_matroska_plane(1920, 2160, 1, 1, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM, &w, &h) == 0 && w == 1920 && h == 1080);
    CHECK(stereo_policy_matroska_plane(1920, 1080, 1, 2, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM, &w, &h) == 0 && w == 1920 && h == 1080);
    CHECK(stereo_policy_matroska_plane(1920, 1080, 1, 1, STEREO_POLICY_LAYOUT_ROWS, &w, &h) == -1);
    CHECK(stereo_policy_matroska_plane(1920, 1080, 0, 1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, &w, &h) == -1);
    /* through the views: ratio 1:1 is full, 2:1 is half, for both packings */
    CHECK(stereo_policy_matroska_plane(3840, 1080, 1, 1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, &w, &h) == 0
        && stereo_policy_video_views(3840, 1080, 1, 1, w, h, -1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, NULL) == 1);
    CHECK(stereo_policy_matroska_plane(1920, 1080, 2, 1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, &w, &h) == 0
        && stereo_policy_video_views(1920, 1080, 2, 1, w, h, -1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, NULL) == 1);
    /* known limit: a plane as large as the frame is the elements' default, says nothing, and the shape shown (32:9) decides */
    CHECK(stereo_policy_matroska_plane(1920, 2160, 1, 1, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM, &w, &h) == 0
        && stereo_policy_video_views(1920, 2160, 1, 1, w, h, -1, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM, NULL) == 1);
    CHECK(stereo_policy_matroska_plane(1920, 1080, 1, 2, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM, &w, &h) == 0
        && stereo_policy_video_views(1920, 1080, 1, 2, w, h, -1, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM, NULL) == 1);
}

static void nameTags(void)
{
    char line[512];
    int rows = 0;
    FILE *file = fopen(VECTORS_DIR "/name-tags.tsv", "r");
    CHECK(file != NULL);
    while (file && fgets(line, sizeof(line), file)) {
        if (line[0] == '#' || line[0] == '\n')
            continue;
        char *name = strtok(line, "\t");
        int v[5];
        int i = 0;
        for (char *field = strtok(NULL, "\t\n"); field && i < 5; field = strtok(NULL, "\t\n"))
            v[i++] = atoi(field);
        CHECK(name != NULL && i == 5);
        int layout, order, views, three_d;
        const int found = stereo_policy_name_tag(name, &layout, &order, &views, &three_d);
        if (found != v[4] || layout != v[0] || order != v[1] || views != v[2] || three_d != v[3])
            fprintf(stderr, "name '%s': got %d/%d/%d/%d/%d\n", name, layout, order, views, three_d, found);
        CHECK(found == v[4] && layout == v[0] && order == v[1] && views == v[2] && three_d == v[3]);
        rows++;
    }
    if (file)
        fclose(file);
    CHECK(rows >= 18);
    CHECK(stereo_policy_name_tag(NULL, NULL, NULL, NULL, NULL) == -1);
}

static void namedLayout(void)
{
    int layout, order, source, views;
    /* a tag with a packing, nothing else says */
    CHECK(stereo_policy_video_layout_named(1920, 1080, NULL, "Name.3D.HSBS.mkv", 0, 0, 0, 0, &layout, &order, &source, &views) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_SIDE_BY_SIDE && source == STEREO_POLICY_SOURCE_NAME && views == 0);
    CHECK(stereo_policy_video_layout_named(3840, 1080, NULL, "Name.FSBS.mkv", 0, 0, 0, 0, &layout, &order, &source, &views) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_SIDE_BY_SIDE && source == STEREO_POLICY_SOURCE_NAME && views == 1);
    CHECK(stereo_policy_video_layout_named(1920, 1080, NULL, "Name.HOU.mkv", 0, 0, 0, 0, &layout, &order, &source, &views) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM && views == 0);
    /* a bare packing word leaves the views to the size rule */
    CHECK(stereo_policy_video_layout_named(1920, 1080, NULL, "Name.SBS.mkv", 0, 0, 0, 0, &layout, &order, &source, &views) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_SIDE_BY_SIDE && views == -1
        && stereo_policy_video_views(1920, 1080, 1, 1, 0, 0, -1, layout, NULL) == 0);
    CHECK(stereo_policy_video_layout_named(3840, 1080, NULL, "Name.SBS.mkv", 0, 0, 0, 0, &layout, &order, &source, &views) == 0);
    CHECK(source == STEREO_POLICY_SOURCE_NAME && stereo_policy_video_views(3840, 1080, 1, 1, 0, 0, -1, layout, NULL) == 1);
    /* a bare 3D: the shape, else the halves, else 2D */
    CHECK(stereo_policy_video_layout_named(3840, 1080, NULL, "Name [3D].mp4", 0, 0, 0, 0, &layout, &order, &source, &views) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_SIDE_BY_SIDE && source == STEREO_POLICY_SOURCE_SHAPE);
    CHECK(stereo_policy_video_layout_named(1920, 1080, NULL, "Name [3D].mp4", STEREO_POLICY_HALVES_SIDE_BY_SIDE, 0, 0, 0, &layout, &order, &source, &views) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_SIDE_BY_SIDE && source == STEREO_POLICY_SOURCE_NAME);
    CHECK(stereo_policy_video_layout_named(1920, 1080, NULL, "Name [3D].mp4", STEREO_POLICY_HALVES_TOP_AND_BOTTOM, 0, 0, 0, &layout, &order, &source, &views) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM && source == STEREO_POLICY_SOURCE_NAME);
    CHECK(stereo_policy_video_layout_named(1920, 1080, NULL, "3D printing tutorial.mp4", STEREO_POLICY_HALVES_UNKNOWN, 0, 0, 0, &layout, &order, &source, &views) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_NONE && source == STEREO_POLICY_SOURCE_NONE);
    /* a tag never overrides a mark or the user's choice */
    CHECK(stereo_policy_video_layout_named(1920, 1080, "topBottomLeftFirst", "Name.HSBS.mkv", 0, 0, 0, 0, &layout, &order, &source, &views) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM && source == STEREO_POLICY_SOURCE_FILE_MARK && views == -1);
    CHECK(stereo_policy_video_layout_named(1920, 1080, "mono", "Name.HSBS.mkv", 0, 0, 0, 0, &layout, &order, &source, &views) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_NONE && source == STEREO_POLICY_SOURCE_FILE_MARK);
    CHECK(stereo_policy_video_layout_named(1920, 1080, NULL, "Name.HSBS.mkv", 0, STEREO_POLICY_USER_FORCE_2D, 0, 0, &layout, &order, &source, &views) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_NONE && source == STEREO_POLICY_SOURCE_USER);
    /* the eye order of the tag, and the user's swap over it */
    CHECK(stereo_policy_video_layout_named(1920, 1080, NULL, "Name.HSBS.RL.mkv", 0, 0, 0, 0, &layout, &order, &source, &views) == 0);
    CHECK(order == STEREO_POLICY_RIGHT_FIRST);
    CHECK(stereo_policy_video_layout_named(1920, 1080, NULL, "Name.HSBS.RL.mkv", 0, 0, 0, 1, &layout, &order, &source, &views) == 0);
    CHECK(order == STEREO_POLICY_LEFT_FIRST);
    /* no tag, no change */
    CHECK(stereo_policy_video_layout_named(3840, 1080, NULL, "Holiday.mp4", 0, 0, 0, 0, &layout, &order, &source, &views) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_SIDE_BY_SIDE && source == STEREO_POLICY_SOURCE_SHAPE);
}

/* A smooth pseudo-random texture of the scene at (x, y), the same for both views but shifted */
static unsigned char halves_scene(int x, int y)
{
    unsigned v = (unsigned)(x / 6) * 2654435761u ^ (unsigned)(y / 6) * 40503u;
    v ^= v >> 13;
    v *= 0x5bd1e995u;
    return (unsigned char)((v >> 8) & 0xff);
}

static void halvesTest(void)
{
    enum { W = 640, H = 360 };
    static unsigned char image[H * W];
    /* side by side: two 320x360 views of one scene, the right one seen 3 pixels to the side */
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W / 2; ++x) {
            image[y * W + x] = halves_scene(x, y);
            image[y * W + W / 2 + x] = halves_scene(x + 3, y);
        }
    CHECK(stereo_policy_halves_test(image, W, H, W) == STEREO_POLICY_HALVES_SIDE_BY_SIDE);
    /* top and bottom */
    for (int y = 0; y < H / 2; ++y)
        for (int x = 0; x < W; ++x) {
            image[y * W + x] = halves_scene(x, y);
            image[(H / 2 + y) * W + x] = halves_scene(x + 3, y);
        }
    CHECK(stereo_policy_halves_test(image, W, H, W) == STEREO_POLICY_HALVES_TOP_AND_BOTTOM);
    /* an ordinary picture, one scene */
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            image[y * W + x] = halves_scene(x, y);
    CHECK(stereo_policy_halves_test(image, W, H, W) == STEREO_POLICY_HALVES_UNKNOWN);
    /* a flat picture says nothing */
    memset(image, 90, sizeof(image));
    CHECK(stereo_policy_halves_test(image, W, H, W) == STEREO_POLICY_HALVES_UNKNOWN);
    CHECK(stereo_policy_halves_test(NULL, W, H, W) == STEREO_POLICY_HALVES_UNKNOWN);
}

static void fullViews(void)
{
    /* side by side: full when wider than the widest single picture (12:5) */
    CHECK(stereo_policy_video_full_views(3840, 1080, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE) == 1);
    CHECK(stereo_policy_video_full_views(2401, 1000, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE) == 1);
    CHECK(stereo_policy_video_full_views(2400, 1000, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE) == 0);
    CHECK(stereo_policy_video_full_views(1920, 1080, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE) == 0);
    /* top and bottom: full when narrower than the narrowest single picture (5:4) */
    CHECK(stereo_policy_video_full_views(1920, 2160, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM) == 1);
    CHECK(stereo_policy_video_full_views(1249, 1000, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM) == 1);
    CHECK(stereo_policy_video_full_views(1250, 1000, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM) == 0);
    CHECK(stereo_policy_video_full_views(1920, 1080, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM) == 0);
    /* interleaved, checkerboard and quincunx: half; whole frames: full */
    CHECK(stereo_policy_video_full_views(3840, 1080, STEREO_POLICY_LAYOUT_ROWS) == 0);
    CHECK(stereo_policy_video_full_views(1920, 1080, STEREO_POLICY_LAYOUT_COLUMNS) == 0);
    CHECK(stereo_policy_video_full_views(1920, 1080, STEREO_POLICY_LAYOUT_CHECKERBOARD) == 0);
    CHECK(stereo_policy_video_full_views(3840, 1080, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE_QUINCUNX) == 0);
    CHECK(stereo_policy_video_full_views(1920, 1080, STEREO_POLICY_LAYOUT_MULTI_VIEW) == 1);
    CHECK(stereo_policy_video_full_views(1920, 1080, STEREO_POLICY_LAYOUT_FRAME_SEQUENTIAL) == 1);
    CHECK(stereo_policy_video_full_views(1920, 1080, STEREO_POLICY_LAYOUT_BLOCK_LACED) == 1);
    CHECK(stereo_policy_video_full_views(1920, 1080, STEREO_POLICY_LAYOUT_NONE) == -1);
    CHECK(stereo_policy_video_full_views(0, 1080, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE) == -1);
    /* single pictures marked side by side or top and bottom carry half views, their doubled forms full ones */
    static const struct {
        int width, height;
    } pictures[] = { { 4, 3 }, { 16, 10 }, { 16, 9 }, { 185, 100 }, { 239, 100 }, { 5, 4 }, { 12, 5 } };
    for (unsigned i = 0; i < sizeof(pictures) / sizeof(pictures[0]); ++i) {
        const int w = pictures[i].width * 100, h = pictures[i].height * 100;
        CHECK(stereo_policy_video_full_views(w, h, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE) == 0);
        CHECK(stereo_policy_video_full_views(w, h, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM) == 0);
        CHECK(stereo_policy_video_full_views(2 * w, h, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE) == 1);
        CHECK(stereo_policy_video_full_views(w, 2 * h, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM) == 1);
    }
}

static void shapes(void)
{
    CHECK(stereo_policy_video_side_by_side_by_shape(3000, 1000) == 1);
    CHECK(stereo_policy_video_side_by_side_by_shape(2999, 1000) == 0);
    CHECK(stereo_policy_video_side_by_side_by_shape(0, 0) == 0);
    CHECK(stereo_policy_picture_pair_by_shape(2000, 1000) == 1);
    CHECK(stereo_policy_picture_pair_by_shape(1999, 1000) == 0);
    CHECK(stereo_policy_picture_pair_by_shape(3600, 1000) == 1);
    CHECK(stereo_policy_picture_pair_by_shape(3601, 1000) == 0);
    CHECK(stereo_policy_picture_pair_by_shape(1000, 2000) == 0);
}

static void fileCorrection(void)
{
    /* in the build folder, which keeps extended attributes on the edition's file systems; skipped where it does not */
    const char *path = "policytest-correction.tmp";
    FILE *file = fopen(path, "w");
    CHECK(file != NULL);
    if (!file)
        return;
    fputs("pair", file);
    fclose(file);
    const int before = stereo_policy_file_swap_eyes(path);
    if (before < 0) {
        printf("policytest: no extended attributes here, the file correction is not checked\n");
        remove(path);
        return;
    }
    CHECK(before == 0);
    CHECK(stereo_policy_set_file_swap_eyes(path, 1) == 0);
    CHECK(stereo_policy_file_swap_eyes(path) == 1);
    CHECK(stereo_policy_set_file_swap_eyes(path, 0) == 0);
    CHECK(stereo_policy_file_swap_eyes(path) == 0);
    CHECK(stereo_policy_set_file_swap_eyes(path, 0) == 0); /* removing what is not there is no error */
    remove(path);
    CHECK(stereo_policy_file_swap_eyes(path) == -1);
    CHECK(stereo_policy_file_swap_eyes(NULL) == -1);
}


/* The per-file choice lives in the programs' state, never in the file: kept, read back as by another process, replaced,
 * forgotten; the file's bytes, attributes and times are as they were; a store that cannot be written says so. */
static void fileChoiceStore(void)
{
    char state[] = "policytest-state-XXXXXX";
    char absolute[4096], entry[4096], other[4096], cwd[2048];
    const char *path = "policytest-choice.tmp";
    struct stat before, after;
    struct stereo_policy_file_choice choice = { 0, 0, 0, 0, 0 }, read;
    CHECK(mkdtemp(state) != NULL);
    CHECK(getcwd(cwd, sizeof(cwd)) != NULL);
    snprintf(absolute, sizeof(absolute), "%s/%s", cwd, state);
    setenv("XDG_STATE_HOME", absolute, 1);
    FILE *file = fopen(path, "w");
    CHECK(file != NULL);
    if (!file)
        return;
    fputs("a wide screenshot", file);
    fclose(file);
    CHECK(stat(path, &before) == 0);
    CHECK(stereo_policy_file_choice(path, &read) == 0);
    CHECK(read.layout == 0 && read.view == 0 && read.swap_eyes == 0);
    /* Not 3D */
    choice.view = STEREO_POLICY_VIEW_MONO;
    CHECK(stereo_policy_set_file_choice(path, &choice) == 0);
    CHECK(stereo_policy_file_choice(path, &read) == 1);
    CHECK(read.view == STEREO_POLICY_VIEW_MONO && read.layout == STEREO_POLICY_LAYOUT_NONE && read.swap_eyes == 0);
    /* the same file by another spelling of its path is the same entry */
    snprintf(other, sizeof(other), "%s/./%s", cwd, path);
    CHECK(stereo_policy_file_choice(other, &read) == 1 && read.view == STEREO_POLICY_VIEW_MONO);
    /* the entry is under the state folder, and another file has none */
    CHECK(stereo_policy_file_choice_entry(path, entry, sizeof(entry)) == 0);
    CHECK(strncmp(entry, absolute, strlen(absolute)) == 0);
    CHECK(access(entry, R_OK) == 0);
    CHECK(stereo_policy_file_choice("policytest-other.tmp", &read) == 0);
    /* every field, replaced as a whole */
    choice.view = STEREO_POLICY_VIEW_STEREO;
    choice.layout = STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM;
    choice.order = STEREO_POLICY_RIGHT_FIRST;
    choice.swap_eyes = 1;
    CHECK(stereo_policy_set_file_choice(path, &choice) == 0);
    CHECK(stereo_policy_file_choice(path, &read) == 1);
    CHECK(read.layout == STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM && read.order == STEREO_POLICY_RIGHT_FIRST && read.view == 0 && read.swap_eyes == 1
        && read.anaglyph == 0);
    for (int layout = STEREO_POLICY_LAYOUT_SIDE_BY_SIDE; layout <= STEREO_POLICY_LAYOUT_DEPTH_SEPARATE; ++layout) {
        choice.layout = layout;
        CHECK(stereo_policy_set_file_choice(path, &choice) == 0);
        CHECK(stereo_policy_file_choice(path, &read) == 1 && read.layout == layout);
    }
    choice.layout = 0;
    choice.swap_eyes = 0;
    choice.anaglyph = STEREO_POLICY_ANAGLYPH_AMBER_BLUE;
    CHECK(stereo_policy_set_file_choice(path, &choice) == 0);
    CHECK(stereo_policy_file_choice(path, &read) == 1 && read.anaglyph == STEREO_POLICY_ANAGLYPH_AMBER_BLUE);
    /* a value outside the lists is refused and the entry stays */
    choice.layout = 99;
    errno = 0;
    CHECK(stereo_policy_set_file_choice(path, &choice) == -1 && errno == EINVAL);
    CHECK(stereo_policy_file_choice(path, &read) == 1 && read.anaglyph == STEREO_POLICY_ANAGLYPH_AMBER_BLUE);
    /* the file itself was never touched: size, times (the change time moves with any attribute) and attributes */
    CHECK(stat(path, &after) == 0);
    CHECK(before.st_size == after.st_size && before.st_mtim.tv_sec == after.st_mtim.tv_sec && before.st_mtim.tv_nsec == after.st_mtim.tv_nsec
        && before.st_ctim.tv_sec == after.st_ctim.tv_sec && before.st_ctim.tv_nsec == after.st_ctim.tv_nsec);
    CHECK(stereo_policy_file_swap_eyes(path) <= 0);
    /* the default choice forgets the file, twice without an error */
    CHECK(stereo_policy_set_file_choice(path, NULL) == 0);
    CHECK(stereo_policy_file_choice(path, &read) == 0);
    CHECK(access(entry, F_OK) != 0);
    CHECK(stereo_policy_set_file_choice(path, NULL) == 0);
    /* a store that cannot be written: the state folder is a file */
    snprintf(other, sizeof(other), "%s/%s", cwd, path);
    setenv("XDG_STATE_HOME", other, 1);
    choice.layout = STEREO_POLICY_LAYOUT_SIDE_BY_SIDE;
    choice.anaglyph = 0;
    errno = 0;
    CHECK(stereo_policy_set_file_choice(path, &choice) == -1 && errno == ENOTDIR);
    CHECK(stereo_policy_file_choice(path, &read) == 0);
    CHECK(stereo_policy_file_choice(NULL, &read) == -1);
    CHECK(stereo_policy_file_choice("line\nbreak", &read) == -1);
    unsetenv("XDG_STATE_HOME");
    remove(path);
    snprintf(other, sizeof(other), "rm -rf '%s'", absolute);
    CHECK(strstr(absolute, "policytest-state-") != NULL && system(other) == 0);
}

static void writeFile(const char *path)
{
    FILE *file = fopen(path, "w");
    if (file) {
        fputs("a picture", file);
        fclose(file);
    }
}

static void countCarried(const char *path, void *data)
{
    if (strstr(path, "/albums/"))
        ++*(int *)data;
}

/* The choice follows a file the program renamed or moved, and a folder's files follow the folder. */
static void fileChoiceMove(void)
{
    char work[] = "policytest-move-XXXXXX", cwd[2048], state[4096], a[4096], b[4096], c[4096], command[8300];
    struct stereo_policy_file_choice choice = { 0, 0, 0, STEREO_POLICY_VIEW_MONO, 0 }, read;
    CHECK(mkdtemp(work) != NULL && getcwd(cwd, sizeof(cwd)) != NULL);
    snprintf(state, sizeof(state), "%s/%s/state", cwd, work);
    setenv("XDG_STATE_HOME", state, 1);
    snprintf(a, sizeof(a), "%s/%s/a.png", cwd, work);
    snprintf(b, sizeof(b), "%s/%s/b.png", cwd, work);
    snprintf(c, sizeof(c), "%s/%s/c.png", cwd, work);
    writeFile(a);
    CHECK(stereo_policy_set_file_choice(a, &choice) == 0);
    /* a copy: the file is still at its old path, nothing moves */
    writeFile(b);
    CHECK(stereo_policy_move_file_choice(a, b, NULL, NULL) == 0);
    CHECK(stereo_policy_file_choice(a, &read) == 1 && stereo_policy_file_choice(b, &read) == 0);
    remove(b);
    /* a rename */
    CHECK(rename(a, b) == 0);
    CHECK(stereo_policy_file_choice(b, &read) == 0);
    CHECK(stereo_policy_move_file_choice(a, b, NULL, NULL) == 1);
    CHECK(stereo_policy_file_choice(b, &read) == 1 && read.view == STEREO_POLICY_VIEW_MONO);
    CHECK(stereo_policy_file_choice(a, &read) == 0);
    /* a second program that saw the same rename changes nothing */
    CHECK(stereo_policy_move_file_choice(a, b, NULL, NULL) == 0);
    CHECK(stereo_policy_file_choice(b, &read) == 1 && read.view == STEREO_POLICY_VIEW_MONO);
    /* a file with no choice moved over one that has one: that choice was for the file it replaced */
    writeFile(c);
    CHECK(rename(c, b) == 0);
    CHECK(stereo_policy_move_file_choice(c, b, NULL, NULL) == 0);
    CHECK(stereo_policy_file_choice(b, &read) == 0);
    /* a file with a choice moved over one with another choice: the moved file's choice is the one kept */
    writeFile(a);
    choice.view = 0;
    choice.swap_eyes = 1;
    CHECK(stereo_policy_set_file_choice(a, &choice) == 0);
    choice.swap_eyes = 0;
    choice.layout = STEREO_POLICY_LAYOUT_ROWS;
    CHECK(stereo_policy_set_file_choice(b, &choice) == 0);
    CHECK(rename(a, b) == 0);
    CHECK(stereo_policy_move_file_choice(a, b, NULL, NULL) == 1);
    CHECK(stereo_policy_file_choice(b, &read) == 1 && read.swap_eyes == 1 && read.layout == 0);
    /* into another folder, and then the folder itself is renamed: the files below it keep their choices */
    snprintf(a, sizeof(a), "%s/%s/album", cwd, work);
    snprintf(c, sizeof(c), "%s/%s/album/deep", cwd, work);
    CHECK(mkdir(a, 0700) == 0 && mkdir(c, 0700) == 0);
    snprintf(c, sizeof(c), "%s/%s/album/deep/b.png", cwd, work);
    CHECK(rename(b, c) == 0);
    CHECK(stereo_policy_move_file_choice(b, c, NULL, NULL) == 1);
    CHECK(stereo_policy_file_choice(c, &read) == 1 && read.swap_eyes == 1);
    snprintf(b, sizeof(b), "%s/%s/album/top.png", cwd, work);
    writeFile(b);
    choice.layout = STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM;
    CHECK(stereo_policy_set_file_choice(b, &choice) == 0);
    snprintf(b, sizeof(b), "%s/%s/albums", cwd, work);
    CHECK(rename(a, b) == 0);
    int told = 0;
    CHECK(stereo_policy_move_file_choice(a, b, countCarried, &told) == 2 && told == 2);
    snprintf(c, sizeof(c), "%s/%s/albums/deep/b.png", cwd, work);
    CHECK(stereo_policy_file_choice(c, &read) == 1 && read.swap_eyes == 1);
    snprintf(c, sizeof(c), "%s/%s/albums/top.png", cwd, work);
    CHECK(stereo_policy_file_choice(c, &read) == 1 && read.layout == STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM);
    snprintf(c, sizeof(c), "%s/%s/album/top.png", cwd, work);
    CHECK(stereo_policy_file_choice(c, &read) == 0);
    /* a folder whose name only starts like the moved one is another folder */
    CHECK(stereo_policy_move_file_choice(a, b, NULL, NULL) == 0);
    /* bad arguments, and a target that is not there */
    errno = 0;
    CHECK(stereo_policy_move_file_choice(NULL, b, NULL, NULL) == -1 && errno == EINVAL);
    snprintf(c, sizeof(c), "%s/%s/nowhere.png", cwd, work);
    CHECK(stereo_policy_move_file_choice(a, c, NULL, NULL) == -1);
    unsetenv("XDG_STATE_HOME");
    snprintf(command, sizeof(command), "rm -rf '%s/%s'", cwd, work);
    CHECK(strstr(work, "policytest-move-") != NULL && system(command) == 0);
}

/* The store drops the choices of files that are gone, a bounded step at each write. */
static void fileChoicePrune(void)
{
    char work[] = "policytest-prune-XXXXXX", cwd[2048], state[4096], path[4096], kept[4096], command[8300];
    struct stereo_policy_file_choice choice = { 0, 0, 0, STEREO_POLICY_VIEW_MONO, 0 }, read;
    const int files = STEREO_POLICY_FILE_PRUNE_STEP * 2 + 8;
    CHECK(mkdtemp(work) != NULL && getcwd(cwd, sizeof(cwd)) != NULL);
    snprintf(state, sizeof(state), "%s/%s/state", cwd, work);
    setenv("XDG_STATE_HOME", state, 1);
    for (int i = 0; i < files; ++i) {
        snprintf(path, sizeof(path), "%s/%s/%d.png", cwd, work, i);
        writeFile(path);
        CHECK(stereo_policy_set_file_choice(path, &choice) == 0);
    }
    /* nothing is gone: a whole round drops nothing */
    CHECK(stereo_policy_prune_file_choices(files) == 0);
    /* every second file is deleted; its choice stays readable by path until the store is written or pruned */
    for (int i = 0; i < files; i += 2) {
        snprintf(path, sizeof(path), "%s/%s/%d.png", cwd, work, i);
        CHECK(remove(path) == 0);
    }
    snprintf(path, sizeof(path), "%s/%s/0.png", cwd, work);
    CHECK(stereo_policy_file_choice(path, &read) == 1);
    /* one write looks at one step of the store, not at all of it */
    snprintf(kept, sizeof(kept), "%s/%s/1.png", cwd, work);
    choice.swap_eyes = 1;
    CHECK(stereo_policy_set_file_choice(kept, &choice) == 0);
    int left = 0;
    for (int i = 0; i < files; i += 2) {
        snprintf(path, sizeof(path), "%s/%s/%d.png", cwd, work, i);
        left += stereo_policy_file_choice(path, &read) == 1;
    }
    CHECK(left > 0 && left < files / 2);
    CHECK(left >= files / 2 - STEREO_POLICY_FILE_PRUNE_STEP);
    /* and going round, the next writes reach the rest */
    for (int round = 0; round < 3; ++round)
        CHECK(stereo_policy_set_file_choice(kept, &choice) == 0);
    left = 0;
    for (int i = 0; i < files; ++i) {
        snprintf(path, sizeof(path), "%s/%s/%d.png", cwd, work, i);
        const int has = stereo_policy_file_choice(path, &read) == 1;
        CHECK(has == (i % 2 == 1));
        left += has;
    }
    CHECK(left == files / 2);
    /* a file whose folder went with it is gone too */
    snprintf(path, sizeof(path), "%s/%s/folder", cwd, work);
    CHECK(mkdir(path, 0700) == 0);
    snprintf(path, sizeof(path), "%s/%s/folder/in.png", cwd, work);
    writeFile(path);
    CHECK(stereo_policy_set_file_choice(path, &choice) == 0);
    CHECK(remove(path) == 0);
    snprintf(command, sizeof(command), "%s/%s/folder", cwd, work);
    CHECK(rmdir(command) == 0);
    CHECK(stereo_policy_prune_file_choices(files + 8) == 1);
    CHECK(stereo_policy_file_choice(path, &read) == 0);
    /* a file on a drive that is not connected keeps its choice: its record names another device than the folder that
     * is left. The record is written here as the store writes it, with a device no folder of this test is on. */
    snprintf(path, sizeof(path), "%s/%s/drive", cwd, work);
    CHECK(mkdir(path, 0700) == 0);
    snprintf(path, sizeof(path), "%s/%s/drive/film.mkv", cwd, work);
    writeFile(path);
    CHECK(stereo_policy_set_file_choice(path, &choice) == 0);
    CHECK(stereo_policy_file_choice_entry(path, kept, sizeof(kept)) == 0);
    FILE *entry = fopen(kept, "w");
    CHECK(entry != NULL);
    if (entry) {
        fprintf(entry, "stereo-policy-file-choice 1\npath=%s\nlayout=0\norder=0\nanaglyph=0\nview=3\nswap-eyes=0\ndevice=18446744073709551000\ninode=7\n", path);
        fclose(entry);
    }
    CHECK(remove(path) == 0);
    CHECK(stereo_policy_prune_file_choices(files + 8) == 0);
    CHECK(stereo_policy_file_choice(path, &read) == 1 && read.view == STEREO_POLICY_VIEW_MONO);
    unsetenv("XDG_STATE_HOME");
    snprintf(command, sizeof(command), "rm -rf '%s/%s'", cwd, work);
    CHECK(strstr(work, "policytest-prune-") != NULL && system(command) == 0);
}

/* A scene of smooth texture: sums of waves, one set per seed, no two seeds alike. */
static double scene(double x, double y, int seed)
{
    return 128 + 50 * sin(x * (0.21 + 0.013 * seed) + y * 0.13) + 35 * sin(x * 0.047 - y * (0.31 + 0.007 * seed)) + 25 * sin(x * 0.11 * (seed + 1) + y * 0.19)
        + 20 * sin(x * 0.37 + y * 0.29 * (seed + 2));
}

/* Both views side by side, w by h each: the right view is the left one seen from nearer or farther (shift pixels, more at
 * the bottom), a row lower (down), with its own gain. unrelated puts another scene on the right, wide one scene across both. */
static unsigned char *picture(int w, int h, double shift, int down, double gain, int unrelated, int wide, int copy)
{
    unsigned char *rgb = malloc((size_t)2 * w * h * 3);
    const double k = 192.0 / w; /* the same scene at any size */
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < 2 * w; ++x) {
            double v;
            if (wide)
                v = scene(x * k, y * k, 0);
            else if (x < w || copy)
                v = scene((x % w) * k, y * k, 0);
            else if (unrelated)
                v = scene((x - w) * k, y * k, 3);
            else
                v = gain * scene((x - w) * k + shift * (1 + (double)y / h), (y + down) * k, 0);
            v = v < 0 ? 0 : v > 255 ? 255 : v;
            unsigned char *p = rgb + ((size_t)y * 2 * w + x) * 3;
            p[0] = (unsigned char)v;
            p[1] = (unsigned char)(v * 0.9);
            p[2] = (unsigned char)(v * 0.8);
        }
    }
    return rgb;
}

static int byContent(int w, int h, double shift, int down, double gain, int unrelated, int wide, int copy)
{
    unsigned char *rgb = picture(w, h, shift, down, gain, unrelated, wide, copy);
    const int result = stereo_policy_picture_pair_by_content(rgb, 2 * w, h, 2 * w * 3);
    free(rgb);
    return result;
}

static void contents(void)
{
    /* what two views of one scene are: shifted either way, a row off, another gain */
    CHECK(byContent(192, 108, 6, 0, 1.0, 0, 0, 0) == 1);
    CHECK(byContent(192, 108, -9, 0, 1.0, 0, 0, 0) == 1);
    CHECK(byContent(192, 108, 4, 1, 1.0, 0, 0, 0) == 1);
    CHECK(byContent(192, 108, 5, 0, 0.9, 0, 0, 0) == 1);
    CHECK(byContent(960, 540, 6, 0, 1.0, 0, 0, 0) == 1); /* reduced here to 192 a view */
    /* what they are not: another scene, one wide scene, a copy of one half (proves nothing), a flat picture, too small */
    CHECK(byContent(192, 108, 0, 0, 1.0, 1, 0, 0) == 0);
    CHECK(byContent(192, 108, 0, 0, 1.0, 0, 1, 0) == 0);
    CHECK(byContent(192, 108, 0, 0, 1.0, 0, 0, 1) == 0);
    CHECK(byContent(192, 108, 40, 0, 1.0, 0, 0, 0) == 0); /* beyond the search: a shift of a fifth of a view */
    CHECK(byContent(192, 108, 6, 6, 1.0, 0, 0, 0) == 0); /* six rows off: not two views of one camera pair */
    unsigned char *flat = calloc((size_t)384 * 108 * 3, 1);
    memset(flat, 90, (size_t)384 * 108 * 3);
    CHECK(stereo_policy_picture_pair_by_content(flat, 384, 108, 384 * 3) == 0);
    CHECK(stereo_policy_picture_pair_by_content(flat, 40, 20, 40 * 3) == 0);
    CHECK(stereo_policy_picture_pair_by_content(NULL, 384, 108, 384 * 3) == -1);
    CHECK(stereo_policy_picture_pair_by_content(flat, 1, 108, 3) == -1);
    CHECK(stereo_policy_picture_pair_by_content(flat, 384, 108, 100) == -1);
    free(flat);
}


/* The depth layouts of docs/depth-marks.md: their words, the order (where the picture is), the user's choice and swap,
 * full or half by shape, never by shape alone. */
static void depthLayouts(void)
{
    static const struct {
        const char *name;
        int layout;
        int order;
    } depths[] = {
        { "depthSideBySidePictureFirst", STEREO_POLICY_LAYOUT_DEPTH_SIDE_BY_SIDE, STEREO_POLICY_PICTURE_FIRST },
        { "depthSideBySideDepthFirst", STEREO_POLICY_LAYOUT_DEPTH_SIDE_BY_SIDE, STEREO_POLICY_DEPTH_FIRST },
        { "depthTopBottomPictureFirst", STEREO_POLICY_LAYOUT_DEPTH_TOP_AND_BOTTOM, STEREO_POLICY_PICTURE_FIRST },
        { "depthTopBottomDepthFirst", STEREO_POLICY_LAYOUT_DEPTH_TOP_AND_BOTTOM, STEREO_POLICY_DEPTH_FIRST },
        { "depthGraphicsTopBottom", STEREO_POLICY_LAYOUT_DEPTH_GRAPHICS, STEREO_POLICY_PICTURE_FIRST },
        { "depthBackgroundQuarters", STEREO_POLICY_LAYOUT_DEPTH_BACKGROUND, STEREO_POLICY_PICTURE_FIRST },
        { "depthSeparate", STEREO_POLICY_LAYOUT_DEPTH_SEPARATE, STEREO_POLICY_PICTURE_FIRST },
    };
    int layout, order, anaglyph, source;
    for (size_t i = 0; i < sizeof(depths) / sizeof(depths[0]); ++i) {
        CHECK(stereo_policy_read_mark(depths[i].name, &layout, &order, &anaglyph) == 1);
        CHECK(layout == depths[i].layout && order == depths[i].order && anaglyph == STEREO_POLICY_ANAGLYPH_NONE);
        CHECK(stereo_policy_is_depth_layout(layout) == 1);
    }
    const char *unknown[] = { "depthSideBySide", "depthSideBySideLeftFirst", "depthTopBottom", "depth", "depthSeparateX", "DepthSeparate" };
    for (size_t i = 0; i < sizeof(unknown) / sizeof(unknown[0]); ++i)
        CHECK(stereo_policy_read_mark(unknown[i], &layout, &order, &anaglyph) == 0 && layout == STEREO_POLICY_LAYOUT_NONE);
    CHECK(stereo_policy_is_depth_layout(STEREO_POLICY_LAYOUT_SIDE_BY_SIDE) == 0 && stereo_policy_is_depth_layout(STEREO_POLICY_LAYOUT_NONE) == 0);

    /* a video marked as a depth layout keeps it, and the user's swap does not move the picture */
    CHECK(stereo_policy_video_layout(3840, 1080, "depthSideBySideDepthFirst", STEREO_POLICY_LAYOUT_NONE, 0, 1, &layout, &order, &source) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_DEPTH_SIDE_BY_SIDE && order == STEREO_POLICY_DEPTH_FIRST && source == STEREO_POLICY_SOURCE_FILE_MARK);
    /* the user may choose a depth packing for a frame, not a separate depth map */
    CHECK(stereo_policy_video_layout(1920, 1080, NULL, STEREO_POLICY_LAYOUT_DEPTH_TOP_AND_BOTTOM, STEREO_POLICY_PICTURE_FIRST, 0, &layout, &order,
              &source)
        == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_DEPTH_TOP_AND_BOTTOM && source == STEREO_POLICY_SOURCE_USER);
    CHECK(stereo_policy_video_layout(1920, 1080, NULL, STEREO_POLICY_LAYOUT_DEPTH_SEPARATE, 0, 0, &layout, &order, &source) == -1);
    /* an unmarked frame twice as wide as a picture is side by side by shape, never a picture and its depth */
    CHECK(stereo_policy_video_layout(3840, 1080, NULL, STEREO_POLICY_LAYOUT_NONE, 0, 0, &layout, &order, &source) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_SIDE_BY_SIDE);

    /* full or half: as side by side and top and bottom; four rows of full pictures are narrower than two pictures;
     * quarters are shown at the frame's size; a separate depth map leaves the picture whole */
    CHECK(stereo_policy_video_full_views(3840, 1080, STEREO_POLICY_LAYOUT_DEPTH_SIDE_BY_SIDE) == 1);
    CHECK(stereo_policy_video_full_views(1920, 1080, STEREO_POLICY_LAYOUT_DEPTH_SIDE_BY_SIDE) == 0);
    CHECK(stereo_policy_video_full_views(1920, 2160, STEREO_POLICY_LAYOUT_DEPTH_TOP_AND_BOTTOM) == 1);
    CHECK(stereo_policy_video_full_views(1280, 2880, STEREO_POLICY_LAYOUT_DEPTH_GRAPHICS) == 1);
    CHECK(stereo_policy_video_full_views(1920, 1080, STEREO_POLICY_LAYOUT_DEPTH_GRAPHICS) == 0);
    CHECK(stereo_policy_video_full_views(1920, 1080, STEREO_POLICY_LAYOUT_DEPTH_BACKGROUND) == 0);
    CHECK(stereo_policy_video_full_views(1920, 1080, STEREO_POLICY_LAYOUT_DEPTH_SEPARATE) == 1);
    int plane_w = 0, plane_h = 0;
    CHECK(stereo_policy_matroska_plane(1920, 1080, 2, 1, STEREO_POLICY_LAYOUT_DEPTH_SIDE_BY_SIDE, &plane_w, &plane_h) == 0 && plane_w == 1920);
}

/* A site's mark: YouTube's yt3d keywords, every form (docs/yt3d.md), as one reader for the browser and PlasmaTube */
static int site(const char *const *keywords, int count, int *layout, int *order, int *an, int *ad)
{
    return stereo_policy_site_mark(keywords, count, layout, order, an, ad);
}

static void siteMarks(void)
{
    int layout, order, an, ad;
    static const struct {
        const char *tags[4];
        int found, layout, order;
    } table[] = {
        /* no yt3d tag: no mark */
        { { "music", "live" }, 0, 0, 0 },
        { { 0 }, 0, 0, 0 },
        /* the four arrangements of YouTube's help */
        { { "yt3d:enable=LR" }, 1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, STEREO_POLICY_LEFT_FIRST },
        { { "yt3d:enable=RL" }, 1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, STEREO_POLICY_RIGHT_FIRST },
        { { "yt3d:enable=LonR" }, 1, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM, STEREO_POLICY_LEFT_FIRST },
        { { "yt3d:enable=RonL" }, 1, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM, STEREO_POLICY_RIGHT_FIRST },
        /* the first form */
        { { "yt3d:enable=true" }, 1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, GENERIC_TRUE_ORDER },
        { { "yt3d:enable=false" }, 1, STEREO_POLICY_LAYOUT_NONE, STEREO_POLICY_LEFT_FIRST },
        { { "yt3d:enable=0" }, 1, STEREO_POLICY_LAYOUT_NONE, STEREO_POLICY_LEFT_FIRST },
        /* case, spaces and quotes do not matter */
        { { " YT3D:Enable = lr " }, 1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, STEREO_POLICY_LEFT_FIRST },
        { { "\"yt3d:enable=RL\"" }, 1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, STEREO_POLICY_RIGHT_FIRST },
        /* swap reverses whatever decided, in either order of the tags; alone it is no mark */
        { { "yt3d:enable=LR", "yt3d:swap=true" }, 1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, STEREO_POLICY_RIGHT_FIRST },
        { { "yt3d:swap=true", "yt3d:enable=LonR" }, 1, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM, STEREO_POLICY_RIGHT_FIRST },
        { { "yt3d:enable=RL", "yt3d:swap" }, 1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, STEREO_POLICY_LEFT_FIRST },
        { { "yt3d:enable=LR", "yt3d:swap=false" }, 1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, STEREO_POLICY_LEFT_FIRST },
        { { "yt3d:swap=true" }, 2, 0, 0 },
        /* rectangles: the halves, either way round */
        { { "yt3d:left=0_0_0.5_1", "yt3d:right=0.5_0_1_1" }, 1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, STEREO_POLICY_LEFT_FIRST },
        { { "yt3d:left=0.5_0_1_1", "yt3d:right=0_0_0.5_1" }, 1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, STEREO_POLICY_RIGHT_FIRST },
        { { "yt3d:left=0_0_1_0.5", "yt3d:right=0_0.5_1_1" }, 1, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM, STEREO_POLICY_LEFT_FIRST },
        { { "yt3d:right=0_0_1_0.5", "yt3d:left=0_0.5_1_1" }, 1, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM, STEREO_POLICY_RIGHT_FIRST },
        /* "Kate in 3D!": a malformed number ("0.") is read as far as it can be, and the rectangles with enable=true */
        { { "yt3d:enable=true", "yt3d:aspect=4:3", "yt3d:right=0.5_0_1_1", "yt3d:left=0_0._0.5_1" }, 1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE,
            STEREO_POLICY_LEFT_FIRST },
        { { "yt3d:left=.0_.0_.5_1.", "yt3d:right=.5_0_1_1" }, 1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, STEREO_POLICY_LEFT_FIRST },
        { { "yt3d:left=0,0_0_0,5_1", "yt3d:right=0,5_0_1_1" }, 1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, STEREO_POLICY_LEFT_FIRST },
        { { "yt3d:left=0 0 0.5 1", "yt3d:right=0.5;0;1;1" }, 1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, STEREO_POLICY_LEFT_FIRST },
        /* rectangles beat the first form's side by side; an explicit arrangement beats rectangles */
        { { "yt3d:enable=true", "yt3d:left=0_0_1_0.5", "yt3d:right=0_0.5_1_1" }, 1, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM, STEREO_POLICY_LEFT_FIRST },
        { { "yt3d:left=0_0_1_0.5", "yt3d:right=0_0.5_1_1", "yt3d:enable=LR" }, 1, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, STEREO_POLICY_LEFT_FIRST },
        /* rectangles of no arrangement of this policy, a broken rectangle, an unknown value: a tag was met, no mark */
        { { "yt3d:left=0_0_1_0.4", "yt3d:right=0_0.6_1_1" }, 2, 0, 0 },
        { { "yt3d:left=0_0_0.5", "yt3d:right=0.5_0_1_1" }, 2, 0, 0 },
        { { "yt3d:enable=maybe" }, 2, 0, 0 },
        { { "yt3d:enable=true", "yt3d:left=0_0_0.3_1", "yt3d:right=0.7_0_1_1" }, 2, 0, 0 },
        { { "yt3d:aspect=16:9" }, 2, 0, 0 },
    };
    for (size_t i = 0; i < sizeof(table) / sizeof(table[0]); ++i) {
        int count = 0;
        while (count < 4 && table[i].tags[count])
            ++count;
        const int found = site(table[i].tags, count, &layout, &order, &an, &ad);
        if (found != table[i].found || layout != table[i].layout || order != table[i].order)
            fprintf(stderr, "site mark row %zu (%s ...): found %d layout %d order %d\n", i, count ? table[i].tags[0] : "-", found, layout, order);
        CHECK(found == table[i].found && layout == table[i].layout && order == table[i].order);
    }

    /* the aspect: the shape of one view as the site shows it */
    const char *aspect169[] = { "yt3d:enable=true", "yt3d:aspect=16:9", "yt3d:swap=true" };
    CHECK(site(aspect169, 3, &layout, &order, &an, &ad) == 1 && an == 16000 && ad == 9000);
    const char *aspect178[] = { "yt3d:enable=LR", "yt3d:aspect=1.78:1" };
    CHECK(site(aspect178, 2, &layout, &order, &an, &ad) == 1 && an == 1780 && ad == 1000);
    const char *aspect43[] = { "yt3d:enable=LR", "yt3d:aspect=4/3" };
    CHECK(site(aspect43, 2, &layout, &order, &an, &ad) == 1 && an == 4000 && ad == 3000);
    const char *aspectNumber[] = { "yt3d:enable=LR", "yt3d:aspect=1.777" };
    CHECK(site(aspectNumber, 2, &layout, &order, &an, &ad) == 1 && an == 1777 && ad == 1000);
    const char *aspectBad[] = { "yt3d:enable=LR", "yt3d:aspect=wide" };
    CHECK(site(aspectBad, 2, &layout, &order, &an, &ad) == 1 && an == 0 && ad == 0);
    const char *none[] = { "yt3d:enable=LR" };
    CHECK(site(none, 1, &layout, &order, &an, &ad) == 1 && an == 0 && ad == 0);

    /* the aspect decides full or half views through the plane rule: 3D Maestro (1920x1080, aspect 16:9) holds half views, a
     * 3840x1080 frame of the same aspect full ones; Kate in 3D! (640x480, 4:3) half */
    int decided_by;
    CHECK(stereo_policy_video_views(1920, 1080, 1, 1, 16000, 9000, STEREO_POLICY_UPSAMPLED_UNKNOWN, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, &decided_by) == 0
        && decided_by == STEREO_POLICY_VIEWS_BY_MARK);
    CHECK(stereo_policy_video_views(3840, 1080, 1, 1, 16000, 9000, STEREO_POLICY_UPSAMPLED_UNKNOWN, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, &decided_by) == 1
        && decided_by == STEREO_POLICY_VIEWS_BY_MARK);
    CHECK(stereo_policy_video_views(640, 480, 1, 1, 4000, 3000, STEREO_POLICY_UPSAMPLED_UNKNOWN, STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, &decided_by) == 0);
    CHECK(stereo_policy_video_views(1280, 720, 1, 1, 16000, 9000, STEREO_POLICY_UPSAMPLED_UNKNOWN, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM, &decided_by) == 0);
    CHECK(stereo_policy_video_views(1280, 1440, 1, 1, 16000, 9000, STEREO_POLICY_UPSAMPLED_UNKNOWN, STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM, &decided_by) == 1);

    /* the list form of a watch page's keywords meta tag reads the same tags; a long tag or a missing list is no crash */
    CHECK(stereo_policy_site_mark_list("guitar, 3D, yt3d:enable=true, yt3d:aspect=16:9, yt3d:swap=true", &layout, &order, &an, &ad) == 1);
    CHECK(layout == STEREO_POLICY_LAYOUT_SIDE_BY_SIDE && order == GENERIC_TRUE_SWAPPED_ORDER && an == 16000 && ad == 9000);
    CHECK(stereo_policy_site_mark_list("yt3d:left=0_0._0.5_1\nyt3d:right=0.5_0_1_1", &layout, &order, &an, &ad) == 1 && layout == STEREO_POLICY_LAYOUT_SIDE_BY_SIDE);
    CHECK(stereo_policy_site_mark_list("music, live", &layout, &order, &an, &ad) == 0);
    CHECK(stereo_policy_site_mark_list("", &layout, &order, &an, &ad) == 0);
    CHECK(stereo_policy_site_mark_list(NULL, &layout, &order, &an, &ad) == -1);
    CHECK(site(NULL, 1, &layout, &order, &an, &ad) == -1 && site(NULL, 0, &layout, &order, &an, &ad) == 0 && site(none, -1, &layout, &order, &an, &ad) == -1);
    char longtag[1200];
    memset(longtag, 'a', sizeof(longtag));
    memcpy(longtag, "yt3d:enable=", 12);
    longtag[sizeof(longtag) - 1] = 0;
    CHECK(stereo_policy_site_mark_list(longtag, &layout, &order, &an, &ad) == 0);

    /* the words the other readers take */
    const char *word;
    CHECK(stereo_policy_site_mark_word(STEREO_POLICY_LAYOUT_SIDE_BY_SIDE, STEREO_POLICY_RIGHT_FIRST, &word) == 1 && strcmp(word, "sideBySideRightFirst") == 0);
    CHECK(stereo_policy_site_mark_word(STEREO_POLICY_LAYOUT_TOP_AND_BOTTOM, STEREO_POLICY_LEFT_FIRST, &word) == 1 && strcmp(word, "topBottomLeftFirst") == 0);
    CHECK(stereo_policy_site_mark_word(STEREO_POLICY_LAYOUT_NONE, STEREO_POLICY_LEFT_FIRST, &word) == 1 && strcmp(word, "mono") == 0);
    CHECK(stereo_policy_site_mark_word(STEREO_POLICY_LAYOUT_CHECKERBOARD, STEREO_POLICY_LEFT_FIRST, &word) == -1);
    for (size_t i = 0; i < sizeof(table) / sizeof(table[0]); ++i) {
        int count = 0, l, o, a;
        while (count < 4 && table[i].tags[count])
            ++count;
        if (site(table[i].tags, count, &l, &o, &an, &ad) == 1) {
            stereo_policy_site_mark_word(l, o, &word);
            CHECK(stereo_policy_read_mark(word, &l, &o, &a) == 1);
        }
    }
}

/* The shape rule's 2.40:1 false positive. A mono scope film is no pair: an unmarked frame is side by side only
 * from three times as wide as high (two 16:9 pictures are 3.56:1), never at 2.35, 2.39 or 2.40. */
static void scopeFilm(void)
{
    int layout, order, source;
    static const int sizes[][2] = { { 1920, 800 }, { 2048, 858 }, { 1920, 804 }, { 2560, 1080 }, { 3840, 1600 }, { 2880, 1080 } };
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
        CHECK(stereo_policy_video_layout(sizes[i][0], sizes[i][1], NULL, STEREO_POLICY_LAYOUT_NONE, 0, 0, &layout, &order, &source) == 0);
        CHECK(layout == STEREO_POLICY_LAYOUT_NONE && source == STEREO_POLICY_SOURCE_NONE);
    }
    CHECK(stereo_policy_video_layout(3840, 1080, NULL, STEREO_POLICY_LAYOUT_NONE, 0, 0, &layout, &order, &source) == 0);
    CHECK(layout == STEREO_POLICY_LAYOUT_SIDE_BY_SIDE && source == STEREO_POLICY_SOURCE_SHAPE);
    CHECK(stereo_policy_video_layout(2400, 800, NULL, STEREO_POLICY_LAYOUT_NONE, 0, 0, &layout, &order, &source) == 0 && layout == STEREO_POLICY_LAYOUT_SIDE_BY_SIDE);
}

/* The depth of a display: the one source of the sunk and popped limits, per display kind and size, with the person's choice on top */
static int near_to(double a, double b, double tolerance) { return fabs(a - b) <= tolerance; }

static void displayDepth(void)
{
    struct stereo_policy_depth d;
    /* the reference: a 24 inch monitor, 531 x 299 mm, framed: the desktop's own defaults, 10 and 4 pixels, seen from 0.8 m */
    CHECK(stereo_policy_display_depth(STEREO_POLICY_DISPLAY_FRAMED, 531, 299, 100, 0, 0, &d) == 0);
    CHECK(near_to(d.sunk_px, 10.0, 0.01) && near_to(d.popped_px, 4.0, 0.01) && d.viewing_distance_mm == 797 && d.size_known == 1);
    /* a 46 inch television (1018 x 573 mm) from 1.8 m, a 65 inch one (1439 x 809 mm) from 2.7 m, a laptop (345 x 194 mm): the same
     * angle, so about the same pixels: framed screens of any size are coherent */
    CHECK(stereo_policy_display_depth(STEREO_POLICY_DISPLAY_FRAMED, 1018, 573, 100, 0, 0, &d) == 0);
    CHECK(near_to(d.sunk_px, 11.8, 0.3) && d.viewing_distance_mm > 1700 && d.viewing_distance_mm < 1900);
    CHECK(stereo_policy_display_depth(STEREO_POLICY_DISPLAY_FRAMED, 1439, 809, 100, 0, 0, &d) == 0);
    CHECK(near_to(d.sunk_px, 12.4, 0.3) && d.viewing_distance_mm > 2600 && d.viewing_distance_mm < 2800);
    CHECK(stereo_policy_display_depth(STEREO_POLICY_DISPLAY_FRAMED, 345, 194, 100, 0, 0, &d) == 0);
    CHECK(near_to(d.sunk_px, 11.6, 0.3) && d.viewing_distance_mm == 600);
    /* the kind: a headset takes 2.5 times the separation at its window distance (2.2 times the reference monitor), a screen in colours 0.7 times, popped in the same ratio to sunk */
    struct stereo_policy_depth h, a, f;
    CHECK(stereo_policy_display_depth(STEREO_POLICY_DISPLAY_FRAMED, 531, 299, 100, 0, 0, &f) == 0);
    CHECK(stereo_policy_display_depth(STEREO_POLICY_DISPLAY_HEADSET, 531, 299, 100, 0, 0, &h) == 0);
    CHECK(stereo_policy_display_depth(STEREO_POLICY_DISPLAY_ANAGLYPH, 531, 299, 100, 0, 0, &a) == 0);
    CHECK(h.sunk_px > 2.1 * f.sunk_px && h.sunk_px < 2.4 * f.sunk_px && near_to(a.sunk_px, 0.7 * f.sunk_px, 0.01));
    CHECK(near_to(h.popped_px / h.sunk_px, 0.4, 0.001) && h.viewing_distance_mm == 700);
    /* the person's choice on top: a strength scales the display's default, an absolute value replaces a limit */
    CHECK(stereo_policy_display_depth(STEREO_POLICY_DISPLAY_FRAMED, 531, 299, 150, 0, 0, &d) == 0);
    CHECK(near_to(d.sunk_px, 15.0, 0.01) && near_to(d.popped_px, 6.0, 0.01));
    CHECK(stereo_policy_display_depth(STEREO_POLICY_DISPLAY_FRAMED, 531, 299, 150, 20, 0, &d) == 0);
    CHECK(near_to(d.sunk_px, 20.0, 0.01) && near_to(d.popped_px, 6.0, 0.01));
    CHECK(stereo_policy_display_depth(STEREO_POLICY_DISPLAY_FRAMED, 531, 299, 0, 0, 0, &d) == 0 && d.sunk_px == 0 && d.popped_px == 0);
    /* a size that is not known is the reference monitor, and says so */
    CHECK(stereo_policy_display_depth(STEREO_POLICY_DISPLAY_FRAMED, 0, 0, 100, 0, 0, &d) == 0);
    CHECK(near_to(d.sunk_px, 10.0, 0.01) && d.size_known == 0);
    /* a bad argument */
    CHECK(stereo_policy_display_depth(3, 531, 299, 100, 0, 0, &d) == -1);
    CHECK(stereo_policy_display_depth(-1, 531, 299, 100, 0, 0, &d) == -1);
    CHECK(stereo_policy_display_depth(0, 531, 299, -1, 0, 0, &d) == -1);
    CHECK(stereo_policy_display_depth(0, 531, 299, 1001, 0, 0, &d) == -1);
    CHECK(stereo_policy_display_depth(0, 531, 299, 100, -1, 0, &d) == -1);
    CHECK(stereo_policy_display_depth(0, 531, 299, 100, 0, 0, NULL) == -1);
}

/* The eye cameras of a real 3D scene, by the kind of display: half as far apart on a framed screen as on a headset. */
static void sceneEyeDistance(void)
{
    double mm = 0;
    CHECK(stereo_policy_scene_eye_distance(STEREO_POLICY_DISPLAY_FRAMED, &mm) == 0 && mm == 32.5);
    CHECK(stereo_policy_scene_eye_distance(STEREO_POLICY_DISPLAY_HEADSET, &mm) == 0 && mm == 65.0);
    CHECK(stereo_policy_scene_eye_distance(STEREO_POLICY_DISPLAY_ANAGLYPH, &mm) == 0 && mm == 32.5);
    /* a kind on either side of the list, and the compositor's "unknown": refused, with nothing written */
    mm = 7;
    CHECK(stereo_policy_scene_eye_distance(-1, &mm) == -1 && mm == 7);
    CHECK(stereo_policy_scene_eye_distance(3, &mm) == -1 && mm == 7);
    CHECK(stereo_policy_scene_eye_distance(0x7fffffff, &mm) == -1 && mm == 7);
    CHECK(stereo_policy_scene_eye_distance(STEREO_POLICY_DISPLAY_FRAMED, NULL) == -1);
}

int main(void)
{
    marks();
    depthLayouts();
    fileCorrection();
    fileChoiceStore();
    fileChoiceMove();
    fileChoicePrune();
    videoLayout();
    fullViews();
    videoViewsTable();
    matroskaOnePlane();
    matroskaPlane();
    halvesTest();
    nameTags();
    namedLayout();
    shapes();
    contents();
    siteMarks();
    scopeFilm();
    displayDepth();
    sceneEyeDistance();
    if (failures)
        fprintf(stderr, "%d check(s) failed\n", failures);
    else
        printf("policytest: all checks passed\n");
    return failures ? 1 : 0;
}
