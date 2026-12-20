/* SPDX-License-Identifier: GPL-2.0-or-later */
/* SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com> */

/* Whether the two halves of an unmarked still picture are views of one scene. Shape only says a picture may be a pair
 * (stereo_policy_picture_pair_by_shape()); the pixels say whether it is. */

#include "stereo-policy.h"

#include <math.h>
#include <stdlib.h>

#ifndef VIEW_WIDTH_MAX
#define VIEW_WIDTH_MAX 192 /* the views are compared at no more than this width */
#endif
#ifndef BLOCK
#define BLOCK 16 /* side of a block, in compared pixels */
#endif
#ifndef SHIFT_MAX_DIV
#define SHIFT_MAX_DIV 8 /* the horizontal search: one eighth of a view's width, either way */
#endif
#ifndef VERTICAL_MAX
#define VERTICAL_MAX 2 /* the vertical search, in compared pixels, either way */
#endif
#ifndef TEXTURE_MIN
#define TEXTURE_MIN 3.0f /* a block with a smaller standard deviation of luminance matches anything and says nothing */
#endif
#ifndef BLOCKS_MIN
#define BLOCKS_MIN 4 /* textured blocks needed to decide */
#endif
#ifndef MATCH_MIN
#define MATCH_MIN 0.85f /* normalised cross-correlation of a matched block */
#endif
#ifndef MATCHED_SHARE
#define MATCHED_SHARE 0.60f /* share of the textured blocks that match */
#endif
#ifndef COPY_NCC
#define COPY_NCC 0.999f /* a block this correlated at no shift ... */
#endif
#ifndef COPY_DIFFERENCE
#define COPY_DIFFERENCE 1.0f /* ... and this close in luminance, on average, is a copy */
#endif
#ifndef LEVEL_SHARE
#define LEVEL_SHARE 0.70f /* share of the matched blocks within one pixel vertically */
#endif

/* Luminance of each view, the box-averaged mean of whole pixels (Rec. 601 weights), views of vw by vh. */
static void views(const unsigned char *rgb, int stride, int factor, int half, int vw, int vh, float *left, float *right)
{
    for (int view = 0; view < 2; ++view) {
        float *out = view ? right : left;
        for (int y = 0; y < vh; ++y) {
            for (int x = 0; x < vw; ++x) {
                long sum = 0;
                for (int j = 0; j < factor; ++j) {
                    const unsigned char *p = rgb + (long)(y * factor + j) * stride + (long)(view * half + x * factor) * 3;
                    for (int i = 0; i < factor; ++i, p += 3)
                        sum += 299 * p[0] + 587 * p[1] + 114 * p[2];
                }
                out[y * vw + x] = (float)sum / (1000.0f * factor * factor);
            }
        }
    }
}

int stereo_policy_picture_pair_by_content(const unsigned char *rgb, int width, int height, int stride)
{
    if (!rgb || width < 2 || height < 1 || stride < width * 3)
        return -1;
    const int half = width / 2;
    const int factor = (half + VIEW_WIDTH_MAX - 1) / VIEW_WIDTH_MAX;
    const int vw = half / factor;
    const int vh = height / factor;
    const int shift = vw / SHIFT_MAX_DIV;
    if (vw < 4 * BLOCK || vh < 2 * BLOCK)
        return 0;
    float *left = malloc(sizeof(float) * vw * vh * 2);
    if (!left)
        return -1;
    float *right = left + vw * vh;
    views(rgb, stride, factor, half, vw, vh, left, right);

    int textured = 0, matched = 0, level = 0;
    for (int by = VERTICAL_MAX; by + BLOCK <= vh - VERTICAL_MAX; by += BLOCK) {
        for (int bx = 0; bx + BLOCK <= vw; bx += BLOCK) {
            float mean = 0;
            for (int y = 0; y < BLOCK; ++y)
                for (int x = 0; x < BLOCK; ++x)
                    mean += left[(by + y) * vw + bx + x];
            mean /= BLOCK * BLOCK;
            float energy = 0;
            for (int y = 0; y < BLOCK; ++y)
                for (int x = 0; x < BLOCK; ++x) {
                    const float d = left[(by + y) * vw + bx + x] - mean;
                    energy += d * d;
                }
            if (sqrtf(energy / (BLOCK * BLOCK)) < TEXTURE_MIN)
                continue;
            float best = -2;
            int best_dy = 0, best_dx = 0;
            float best_difference = 0;
            for (int dy = -VERTICAL_MAX; dy <= VERTICAL_MAX; ++dy) {
                for (int dx = -shift; dx <= shift; ++dx) {
                    if (bx + dx < 0 || bx + dx + BLOCK > vw)
                        continue;
                    float other = 0;
                    for (int y = 0; y < BLOCK; ++y)
                        for (int x = 0; x < BLOCK; ++x)
                            other += right[(by + dy + y) * vw + bx + dx + x];
                    other /= BLOCK * BLOCK;
                    float cross = 0, other_energy = 0;
                    for (int y = 0; y < BLOCK; ++y)
                        for (int x = 0; x < BLOCK; ++x) {
                            const float a = left[(by + y) * vw + bx + x] - mean;
                            const float b = right[(by + dy + y) * vw + bx + dx + x] - other;
                            cross += a * b;
                            other_energy += b * b;
                        }
                    if (other_energy <= 0)
                        continue;
                    const float ncc = cross / sqrtf(energy * other_energy);
                    if (ncc > best) {
                        best = ncc;
                        best_dy = dy;
                        best_dx = dx;
                        best_difference = 0;
                        if (dx == 0 && dy == 0 && ncc > COPY_NCC) {
                            for (int y = 0; y < BLOCK; ++y)
                                for (int x = 0; x < BLOCK; ++x)
                                    best_difference += fabsf(left[(by + y) * vw + bx + x] - right[(by + y) * vw + bx + x]);
                            best_difference /= BLOCK * BLOCK;
                        }
                    }
                }
            }
            if (best_dx == 0 && best_dy == 0 && best > COPY_NCC && best_difference < COPY_DIFFERENCE)
                continue; /* a copy of the block: the same on a flat screen or a wallpaper as in a pair with no depth, it proves nothing */
            ++textured;
            if (best >= MATCH_MIN) {
                ++matched;
                if (abs(best_dy) <= 1)
                    ++level;
            }
        }
    }
    free(left);
    return textured >= BLOCKS_MIN && matched >= (int)ceilf(MATCHED_SHARE * textured) && level >= (int)ceilf(LEVEL_SHARE * matched);
}

/* Are the two halves of an unmarked picture certainly two different pictures? (row 1311; the header says how.) */

#ifndef TWO_VIEW
#define TWO_VIEW STEREO_POLICY_TWO_PICTURES_VIEW /* a half is compared at no more than this width */
#endif
#define TWO_BLOCK 16 /* side of a block, in sample pixels */
#ifndef TWO_VERTICAL
#define TWO_VERTICAL 4 /* the vertical search, in sample pixels, either way */
#endif
#ifndef TWO_SEARCH_DIV
#define TWO_SEARCH_DIV 8 /* the horizontal search: an eighth of a half's width, either way */
#endif
#ifndef TWO_TEXTURE
#define TWO_TEXTURE 4.0 /* a block with a smaller standard deviation of brightness says nothing */
#endif
#ifndef TWO_ACROSS
#define TWO_ACROSS 0.25 /* share of a block's gradient energy that runs across its columns, at least */
#endif
#ifndef TWO_ABSENT
#define TWO_ABSENT 0.5f /* a block whose best normalised correlation in the other half is under this is absent from it */
#endif

/* One half reduced to vw by vh: the mean of the source pixels whose centres fall in each sample pixel (a box), as
 * three planes of colour and one of brightness (Rec. 601 weights, rounded to whole levels). */
static void two_reduce(const unsigned char *rgb, int stride, int x0, int half, int height, int vw, int vh, float *planes, float *luma)
{
    const double sx = (double)half / vw;
    const double sy = (double)height / vh;
    for (int y = 0; y < vh; ++y) {
        /* source rows whose centre (j + 0.5) lies in [y * sy, (y + 1) * sy) */
        int j0 = (int)ceil(y * sy - 0.5), j1 = (int)ceil((y + 1) * sy - 0.5);
        if (j0 < 0)
            j0 = 0;
        if (j1 > height)
            j1 = height;
        if (j1 <= j0)
            j1 = j0 + 1 <= height ? j0 + 1 : j0;
        for (int x = 0; x < vw; ++x) {
            int i0 = (int)ceil(x * sx - 0.5), i1 = (int)ceil((x + 1) * sx - 0.5);
            if (i0 < 0)
                i0 = 0;
            if (i1 > half)
                i1 = half;
            if (i1 <= i0)
                i1 = i0 + 1 <= half ? i0 + 1 : i0;
            double sum[3] = { 0, 0, 0 };
            for (int j = j0; j < j1; ++j) {
                const unsigned char *p = rgb + (long)j * stride + (long)(x0 + i0) * 3;
                for (int i = i0; i < i1; ++i, p += 3) {
                    sum[0] += p[0];
                    sum[1] += p[1];
                    sum[2] += p[2];
                }
            }
            const double n = (double)(j1 - j0) * (i1 - i0);
            float *out = planes + ((long)y * vw + x) * 3;
            for (int c = 0; c < 3; ++c)
                out[c] = n > 0 ? (float)(sum[c] / n) : 0.0f;
            luma[(long)y * vw + x] = (float)floor((299.0 * out[0] + 587.0 * out[1] + 114.0 * out[2]) / 1000.0 + 0.5);
        }
    }
}

/* Running sums of each channel and of its square over the half b, one row and one column longer than the half. */
static void two_integrals(const float *b, int vw, int vh, double *sum, double *squares)
{
    const int w1 = vw + 1;
    for (int c = 0; c < 3; ++c) {
        double *s = sum + (long)c * w1 * (vh + 1), *q = squares + (long)c * w1 * (vh + 1);
        for (int x = 0; x <= vw; ++x)
            s[x] = q[x] = 0;
        for (int y = 1; y <= vh; ++y) {
            double row = 0, rowq = 0;
            s[(long)y * w1] = q[(long)y * w1] = 0;
            for (int x = 1; x <= vw; ++x) {
                const double v = b[((long)(y - 1) * vw + x - 1) * 3 + c];
                row += v;
                rowq += v * v;
                s[(long)y * w1 + x] = s[(long)(y - 1) * w1 + x] + row;
                q[(long)y * w1 + x] = q[(long)(y - 1) * w1 + x] + rowq;
            }
        }
    }
}

static double two_box(const double *s, int w1, int x, int y, int side)
{
    return s[(long)(y + side) * w1 + x + side] - s[(long)y * w1 + x + side] - s[(long)(y + side) * w1 + x] + s[(long)y * w1 + x];
}

/* The blocks with structure of half a, and how many of them half b lacks. */
static void two_one_way(const float *a, const float *aluma, const float *b, const double *sum, const double *squares, int vw, int vh, int *blocks,
    int *absent)
{
    const int B = TWO_BLOCK, V = TWO_VERTICAL;
    const int S = (vw + TWO_SEARCH_DIV / 2) / TWO_SEARCH_DIV > 0 ? (vw + TWO_SEARCH_DIV / 2) / TWO_SEARCH_DIV : 1;
    const int nby = (vh - 2 * V) / B, nbx = vw / B;
    const int y0 = V + ((vh - 2 * V) - nby * B) / 2, x0 = (vw - nbx * B) / 2;
    const int w1 = vw + 1;
    const long plane = (long)w1 * (vh + 1);
    *blocks = *absent = 0;
    if (nby < 1 || nbx < 1)
        return;
    float z[TWO_BLOCK * TWO_BLOCK * 3];
    for (int by = 0; by < nby; ++by) {
        for (int bx = 0; bx < nbx; ++bx) {
            const int top = y0 + by * B, left = x0 + bx * B;
            /* structure along the rows: brightness that varies, and not only from row to row */
            double mean = 0, energy = 0, across = 0, down = 0;
            for (int y = 0; y < B; ++y)
                for (int x = 0; x < B; ++x)
                    mean += aluma[(long)(top + y) * vw + left + x];
            mean /= B * B;
            for (int y = 0; y < B; ++y)
                for (int x = 0; x < B; ++x) {
                    const double v = aluma[(long)(top + y) * vw + left + x];
                    energy += (v - mean) * (v - mean);
                    if (x + 1 < B) {
                        const double d = aluma[(long)(top + y) * vw + left + x + 1] - v;
                        across += d * d;
                    }
                    if (y + 1 < B) {
                        const double d = aluma[(long)(top + y + 1) * vw + left + x] - v;
                        down += d * d;
                    }
                }
            if (sqrt(energy / (B * B)) < TWO_TEXTURE || across < TWO_ACROSS * (across + down))
                continue;
            ++*blocks;
            /* the block in colour, each channel without its mean */
            double cmean[3] = { 0, 0, 0 }, zz = 0;
            for (int y = 0; y < B; ++y)
                for (int x = 0; x < B; ++x)
                    for (int c = 0; c < 3; ++c)
                        cmean[c] += a[((long)(top + y) * vw + left + x) * 3 + c];
            for (int c = 0; c < 3; ++c)
                cmean[c] /= B * B;
            for (int y = 0; y < B; ++y)
                for (int x = 0; x < B; ++x)
                    for (int c = 0; c < 3; ++c) {
                        const float d = a[((long)(top + y) * vw + left + x) * 3 + c] - (float)cmean[c];
                        z[(y * B + x) * 3 + c] = d;
                        zz += (double)d * d;
                    }
            /* searched from the block's own place outwards: the first correlation of a half or more ends it */
            int found = 0;
            for (int ry = 0; ry <= 2 * V && !found; ++ry) {
                const int dy = ry & 1 ? (ry + 1) / 2 : -(ry / 2);
                for (int rx = 0; rx <= 2 * S && !found; ++rx) {
                    const int dx = rx & 1 ? (rx + 1) / 2 : -(rx / 2);
                    const int wx = left + dx, wy = top + dy;
                    if (wx < 0 || wx + B > vw || wy < 0 || wy + B > vh)
                        continue;
                    double var = 0;
                    for (int c = 0; c < 3; ++c) {
                        const double s = two_box(sum + c * plane, w1, wx, wy, B);
                        var += two_box(squares + c * plane, w1, wx, wy, B) - s * s / (B * B);
                    }
                    if (var <= 1e-9 || zz <= 0)
                        continue;
                    float cross = 0;
                    for (int y = 0; y < B; ++y) {
                        const float *row = b + ((long)(wy + y) * vw + wx) * 3;
                        const float *zr = z + y * B * 3;
                        for (int k = 0; k < B * 3; ++k)
                            cross += zr[k] * row[k];
                    }
                    if (cross / sqrt(zz * var) >= TWO_ABSENT)
                        found = 1;
                }
            }
            if (!found)
                ++*absent;
        }
    }
}

int stereo_policy_picture_two_pictures(const unsigned char *rgb, int width, int height, int stride, int figures[4])
{
    if (figures)
        figures[0] = figures[1] = figures[2] = figures[3] = 0;
    if (!rgb || width < 2 || height < 1 || stride < width * 3)
        return -1;
    const int half = width / 2;
    int vw = half, vh = height;
    if (half > TWO_VIEW) {
        vw = TWO_VIEW;
        vh = (int)floor((double)height * vw / half + 0.5);
        if (vh < 1)
            vh = 1;
    }
    const long n = (long)vw * vh;
    const long integral = 3L * (vw + 1) * (vh + 1);
    float *planes = malloc(sizeof(float) * n * 8);
    double *sums = malloc(sizeof(double) * integral * 4);
    if (!planes || !sums) {
        free(planes);
        free(sums);
        return -1;
    }
    float *left = planes, *right = planes + 3 * n, *lluma = planes + 6 * n, *rluma = planes + 7 * n;
    two_reduce(rgb, stride, 0, half, height, vw, vh, left, lluma);
    two_reduce(rgb, stride, half, half, height, vw, vh, right, rluma);
    double *lsum = sums, *lsq = sums + integral, *rsum = sums + 2 * integral, *rsq = sums + 3 * integral;
    two_integrals(left, vw, vh, lsum, lsq);
    two_integrals(right, vw, vh, rsum, rsq);
    int counts[4];
    two_one_way(left, lluma, right, rsum, rsq, vw, vh, &counts[0], &counts[1]);
    two_one_way(right, rluma, left, lsum, lsq, vw, vh, &counts[2], &counts[3]);
    free(planes);
    free(sums);
    if (figures)
        for (int k = 0; k < 4; ++k)
            figures[k] = counts[k];
    for (int k = 0; k < 4; k += 2)
        if (counts[k] >= STEREO_POLICY_TWO_PICTURES_BLOCKS && 1000L * counts[k + 1] >= (long)STEREO_POLICY_TWO_PICTURES_PERMILLE * counts[k])
            return 1;
    return 0;
}
