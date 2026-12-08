#include "apex_types.h"
#include "apex_hal.h"
#include "apex_ke.h"
#include "apex_mm.h"
#include "apex_drv.h"
#include "apex_gdi_user.h"

/* Clean-room MIT software surface, region/clipping, ROP3 BitBlt, StretchBlt,
 * AlphaBlend, Bresenham line, and dirty-rectangle presentation engine.
 * Modeled on NT/ReactOS win32ss SURFOBJ/CLIPOBJ/ROP3 semantics. */

#define GDI_SURF_POOL_TAG 0x46525347U /* 'GSRF' */

static inline LONG clamp_long(LONG v, LONG lo, LONG hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static inline BOOLEAN rect_is_empty(const GDI_RECT *r) {
    return (!r || r->Right <= r->Left || r->Bottom <= r->Top) ? TRUE : FALSE;
}

static inline BOOLEAN rect_intersect(const GDI_RECT *a, const GDI_RECT *b, GDI_RECT *out) {
    if (rect_is_empty(a) || rect_is_empty(b)) return FALSE;
    LONG l = (a->Left   > b->Left)   ? a->Left   : b->Left;
    LONG t = (a->Top    > b->Top)    ? a->Top    : b->Top;
    LONG r = (a->Right  < b->Right)  ? a->Right  : b->Right;
    LONG bt = (a->Bottom < b->Bottom) ? a->Bottom : b->Bottom;
    if (r <= l || bt <= t) return FALSE;
    if (out) {
        out->Left = l; out->Top = t; out->Right = r; out->Bottom = bt;
    }
    return TRUE;
}

static void rgn_recompute_bounds(APEX_REGION *rgn) {
    if (!rgn || rgn->Count == 0U) {
        if (rgn) {
            rgn->Bounds.Left = rgn->Bounds.Top = rgn->Bounds.Right = rgn->Bounds.Bottom = 0;
        }
        return;
    }
    GDI_RECT b = rgn->Rects[0];
    for (ULONG i = 1U; i < rgn->Count; ++i) {
        if (rgn->Rects[i].Left   < b.Left)   b.Left   = rgn->Rects[i].Left;
        if (rgn->Rects[i].Top    < b.Top)    b.Top    = rgn->Rects[i].Top;
        if (rgn->Rects[i].Right  > b.Right)  b.Right  = rgn->Rects[i].Right;
        if (rgn->Rects[i].Bottom > b.Bottom) b.Bottom = rgn->Rects[i].Bottom;
    }
    rgn->Bounds = b;
}

void GdiRgnSetEmpty(APEX_REGION *rgn) {
    if (!rgn) return;
    rgn->Count = 0U;
    rgn->Bounds.Left = rgn->Bounds.Top = rgn->Bounds.Right = rgn->Bounds.Bottom = 0;
}

void GdiRgnSetRect(APEX_REGION *rgn, LONG l, LONG t, LONG r, LONG b) {
    if (!rgn) return;
    if (r <= l || b <= t) {
        GdiRgnSetEmpty(rgn);
        return;
    }
    rgn->Count = 1U;
    rgn->Rects[0].Left   = l;
    rgn->Rects[0].Top    = t;
    rgn->Rects[0].Right  = r;
    rgn->Rects[0].Bottom = b;
    rgn->Bounds = rgn->Rects[0];
}

BOOLEAN GdiRgnIsEmpty(const APEX_REGION *rgn) {
    return (!rgn || rgn->Count == 0U) ? TRUE : FALSE;
}

BOOLEAN GdiRgnPtInRegion(const APEX_REGION *rgn, LONG x, LONG y) {
    if (!rgn || rgn->Count == 0U) return FALSE;
    if (x < rgn->Bounds.Left || x >= rgn->Bounds.Right ||
        y < rgn->Bounds.Top  || y >= rgn->Bounds.Bottom) {
        return FALSE;
    }
    for (ULONG i = 0U; i < rgn->Count; ++i) {
        const GDI_RECT *rc = &rgn->Rects[i];
        if (x >= rc->Left && x < rc->Right && y >= rc->Top && y < rc->Bottom) {
            return TRUE;
        }
    }
    return FALSE;
}

BOOLEAN GdiRgnIntersectRect(APEX_REGION *rgn, const GDI_RECT *clip) {
    if (!rgn) return FALSE;
    if (rect_is_empty(clip) || rgn->Count == 0U) {
        GdiRgnSetEmpty(rgn);
        return TRUE;
    }
    ULONG out_cnt = 0U;
    for (ULONG i = 0U; i < rgn->Count; ++i) {
        GDI_RECT inter;
        if (rect_intersect(&rgn->Rects[i], clip, &inter)) {
            rgn->Rects[out_cnt++] = inter;
        }
    }
    rgn->Count = out_cnt;
    rgn_recompute_bounds(rgn);
    return TRUE;
}

/* Subtract occluder rectangle from every rect in rgn (splits into up to 4 bands). */
BOOLEAN GdiRgnSubtractRect(APEX_REGION *rgn, const GDI_RECT *occ) {
    if (!rgn || rect_is_empty(occ) || rgn->Count == 0U) return TRUE;
    GDI_RECT next[APEX_MAX_CLIP_RECTS];
    ULONG ncnt = 0U;

    for (ULONG i = 0U; i < rgn->Count; ++i) {
        const GDI_RECT *src = &rgn->Rects[i];
        GDI_RECT inter;
        if (!rect_intersect(src, occ, &inter)) {
            if (ncnt < APEX_MAX_CLIP_RECTS) next[ncnt++] = *src;
            continue;
        }
        /* Top band */
        if (inter.Top > src->Top && ncnt < APEX_MAX_CLIP_RECTS) {
            next[ncnt++] = (GDI_RECT){ src->Left, src->Top, src->Right, inter.Top };
        }
        /* Bottom band */
        if (inter.Bottom < src->Bottom && ncnt < APEX_MAX_CLIP_RECTS) {
            next[ncnt++] = (GDI_RECT){ src->Left, inter.Bottom, src->Right, src->Bottom };
        }
        /* Left band */
        if (inter.Left > src->Left && ncnt < APEX_MAX_CLIP_RECTS) {
            next[ncnt++] = (GDI_RECT){ src->Left, inter.Top, inter.Left, inter.Bottom };
        }
        /* Right band */
        if (inter.Right < src->Right && ncnt < APEX_MAX_CLIP_RECTS) {
            next[ncnt++] = (GDI_RECT){ inter.Right, inter.Top, src->Right, inter.Bottom };
        }
    }

    rgn->Count = ncnt;
    for (ULONG i = 0U; i < ncnt; ++i) rgn->Rects[i] = next[i];
    rgn_recompute_bounds(rgn);
    return TRUE;
}

BOOLEAN GdiRgnUnionRect(APEX_REGION *rgn, const GDI_RECT *add) {
    if (!rgn || rect_is_empty(add)) return FALSE;
    if (rgn->Count == 0U) {
        GdiRgnSetRect(rgn, add->Left, add->Top, add->Right, add->Bottom);
        return TRUE;
    }
    if (rgn->Count < APEX_MAX_CLIP_RECTS) {
        rgn->Rects[rgn->Count++] = *add;
        rgn_recompute_bounds(rgn);
        return TRUE;
    }
    /* Fallback: collapse into bounding box if capacity reached */
    GDI_RECT u = rgn->Bounds;
    if (add->Left   < u.Left)   u.Left   = add->Left;
    if (add->Top    < u.Top)    u.Top    = add->Top;
    if (add->Right  > u.Right)  u.Right  = add->Right;
    if (add->Bottom > u.Bottom) u.Bottom = add->Bottom;
    GdiRgnSetRect(rgn, u.Left, u.Top, u.Right, u.Bottom);
    return TRUE;
}

ULONG GdiRgnAreaPixels(const APEX_REGION *rgn) {
    if (!rgn) return 0U;
    ULONG area = 0U;
    for (ULONG i = 0U; i < rgn->Count; ++i) {
        LONG w = rgn->Rects[i].Right - rgn->Rects[i].Left;
        LONG h = rgn->Rects[i].Bottom - rgn->Rects[i].Top;
        if (w > 0 && h > 0) area += (ULONG)w * (ULONG)h;
    }
    return area;
}

/* ---- Surface lifecycle ---- */

APEX_SURFACE *GdiSurfCreate(ULONG width, ULONG height) {
    if (width == 0U || height == 0U || width > 4096U || height > 4096U) return NULL;
    uint64_t px_count = (uint64_t)width * (uint64_t)height;
    if (px_count > (16ULL * 1024ULL * 1024ULL)) return NULL; /* <= 64 MiB cap */

    APEX_SURFACE *s = (APEX_SURFACE *)ExAllocatePoolWithTag(sizeof(APEX_SURFACE), GDI_SURF_POOL_TAG);
    if (!s) return NULL;
    uint32_t *buf = (uint32_t *)ExAllocatePoolWithTag((SIZE_T)(px_count * 4ULL), GDI_SURF_POOL_TAG);
    if (!buf) {
        ExFreePoolWithTag(s, GDI_SURF_POOL_TAG);
        return NULL;
    }
    for (uint64_t i = 0; i < px_count; ++i) buf[i] = 0U;
    s->Width        = width;
    s->Height       = height;
    s->StridePixels = width;
    s->Bpp          = 32U;
    s->Pixels       = buf;
    s->OwnsBuffer   = TRUE;
    s->RefCount     = 1;
    return s;
}

NTSTATUS GdiSurfWrap(APEX_SURFACE *surf, uint32_t *pixels, ULONG width, ULONG height, ULONG stride_px) {
    if (!surf || !pixels || width == 0U || height == 0U || stride_px < width) {
        return STATUS_INVALID_PARAMETER;
    }
    surf->Width        = width;
    surf->Height       = height;
    surf->StridePixels = stride_px;
    surf->Bpp          = 32U;
    surf->Pixels       = pixels;
    surf->OwnsBuffer   = FALSE;
    surf->RefCount     = 1;
    return STATUS_SUCCESS;
}

void GdiSurfAddRef(APEX_SURFACE *surf) {
    if (!surf) return;
    __sync_add_and_fetch(&surf->RefCount, 1);
}

void GdiSurfRelease(APEX_SURFACE *surf) {
    if (!surf) return;
    if (__sync_sub_and_fetch(&surf->RefCount, 1) == 0) {
        if (surf->OwnsBuffer) {
            if (surf->Pixels) ExFreePoolWithTag(surf->Pixels, GDI_SURF_POOL_TAG);
            ExFreePoolWithTag(surf, GDI_SURF_POOL_TAG);
        }
    }
}

static inline uint32_t eval_rop3(ULONG rop3, uint32_t dst_px, uint32_t src_px, uint32_t pat_px) {
    switch (rop3) {
        case APEX_ROP_SRCCOPY:    return src_px;
        case APEX_ROP_SRCPAINT:   return src_px | dst_px;
        case APEX_ROP_SRCAND:     return src_px & dst_px;
        case APEX_ROP_SRCINVERT:  return src_px ^ dst_px;
        case APEX_ROP_NOTSRCCOPY: return (~src_px) | 0xFF000000U;
        case APEX_ROP_DSTINVERT:  return (~dst_px) | 0xFF000000U;
        case APEX_ROP_PATCOPY:    return pat_px;
        case APEX_ROP_BLACKNESS:  return 0xFF000000U;
        case APEX_ROP_WHITENESS:  return 0xFFFFFFFFU;
        default:                  return src_px;
    }
}

static inline uint32_t blend_argb(uint32_t dst_px, uint32_t src_px, uint8_t const_alpha) {
    uint32_t sa = ((src_px >> 24) & 0xFFU);
    uint32_t eff_a = (sa * (uint32_t)const_alpha) / 255U;
    if (eff_a == 0U) return dst_px;
    if (eff_a == 255U) return 0xFF000000U | (src_px & 0x00FFFFFFU);
    uint32_t inv = 255U - eff_a;
    uint32_t sr = (src_px >> 16) & 0xFFU;
    uint32_t sg = (src_px >> 8)  & 0xFFU;
    uint32_t sb =  src_px        & 0xFFU;
    uint32_t dr = (dst_px >> 16) & 0xFFU;
    uint32_t dg = (dst_px >> 8)  & 0xFFU;
    uint32_t db =  dst_px        & 0xFFU;
    uint32_t r  = (sr * eff_a + dr * inv) / 255U;
    uint32_t g  = (sg * eff_a + dg * inv) / 255U;
    uint32_t b  = (sb * eff_a + db * inv) / 255U;
    return 0xFF000000U | (r << 16) | (g << 8) | b;
}

NTSTATUS GdiSurfFillRect(APEX_SURFACE *dst, const GDI_RECT *rc, uint32_t color, const APEX_REGION *clip) {
    if (!dst || !dst->Pixels || !rc) return STATUS_INVALID_PARAMETER;
    if (rect_is_empty(rc)) return STATUS_SUCCESS;

    APEX_REGION eff;
    if (clip) {
        eff = *clip;
    } else {
        GdiRgnSetRect(&eff, 0, 0, (LONG)dst->Width, (LONG)dst->Height);
    }
    GDI_RECT surf_rc = { 0, 0, (LONG)dst->Width, (LONG)dst->Height };
    GdiRgnIntersectRect(&eff, &surf_rc);
    GdiRgnIntersectRect(&eff, rc);

    for (ULONG i = 0U; i < eff.Count; ++i) {
        const GDI_RECT *c = &eff.Rects[i];
        for (LONG y = c->Top; y < c->Bottom; ++y) {
            uint32_t *row = dst->Pixels + (ULONG)y * dst->StridePixels;
            for (LONG x = c->Left; x < c->Right; ++x) {
                row[x] = color;
            }
        }
    }
    return STATUS_SUCCESS;
}

NTSTATUS GdiSurfBitBlt(APEX_SURFACE *dst, LONG dx, LONG dy, LONG w, LONG h,
                       const APEX_SURFACE *src, LONG sx, LONG sy,
                       ULONG rop3, uint32_t pat_color, const APEX_REGION *clip) {
    if (!dst || !dst->Pixels || w < 0 || h < 0) return STATUS_INVALID_PARAMETER;
    if (w == 0 || h == 0) return STATUS_SUCCESS;

    BOOLEAN needs_src = (rop3 != APEX_ROP_PATCOPY && rop3 != APEX_ROP_BLACKNESS &&
                         rop3 != APEX_ROP_WHITENESS && rop3 != APEX_ROP_DSTINVERT);
    if (needs_src && (!src || !src->Pixels)) return STATUS_INVALID_PARAMETER;

    GDI_RECT req = { dx, dy, dx + w, dy + h };
    APEX_REGION eff;
    if (clip) {
        eff = *clip;
    } else {
        GdiRgnSetRect(&eff, 0, 0, (LONG)dst->Width, (LONG)dst->Height);
    }
    GDI_RECT dst_bounds = { 0, 0, (LONG)dst->Width, (LONG)dst->Height };
    GdiRgnIntersectRect(&eff, &dst_bounds);
    GdiRgnIntersectRect(&eff, &req);

    if (needs_src) {
        /* Also clamp to valid source surface range mapped into destination space */
        GDI_RECT src_mapped = {
            dx - sx,
            dy - sy,
            dx - sx + (LONG)src->Width,
            dy - sy + (LONG)src->Height
        };
        GdiRgnIntersectRect(&eff, &src_mapped);
    }

    BOOLEAN same_surf = (needs_src && src->Pixels == dst->Pixels) ? TRUE : FALSE;
    BOOLEAN rev_y = (same_surf && dy > sy) ? TRUE : FALSE;
    BOOLEAN rev_x = (same_surf && dy == sy && dx > sx) ? TRUE : FALSE;

    for (ULONG r_idx = 0U; r_idx < eff.Count; ++r_idx) {
        ULONG idx = rev_y ? (eff.Count - 1U - r_idx) : r_idx;
        const GDI_RECT *c = &eff.Rects[idx];
        LONG y_start = rev_y ? (c->Bottom - 1) : c->Top;
        LONG y_end   = rev_y ? (c->Top - 1)    : c->Bottom;
        LONG y_step  = rev_y ? -1 : 1;

        for (LONG y = y_start; y != y_end; y += y_step) {
            LONG src_y = sy + (y - dy);
            uint32_t *drow = dst->Pixels + (ULONG)y * dst->StridePixels;
            const uint32_t *srow = needs_src ? (src->Pixels + (ULONG)src_y * src->StridePixels) : NULL;

            LONG x_start = rev_x ? (c->Right - 1) : c->Left;
            LONG x_end   = rev_x ? (c->Left - 1)  : c->Right;
            LONG x_step  = rev_x ? -1 : 1;

            for (LONG x = x_start; x != x_end; x += x_step) {
                uint32_t spx = srow ? srow[sx + (x - dx)] : 0U;
                drow[x] = eval_rop3(rop3, drow[x], spx, pat_color);
            }
        }
    }
    return STATUS_SUCCESS;
}

NTSTATUS GdiSurfStretchBlt(APEX_SURFACE *dst, LONG dx, LONG dy, LONG dw, LONG dh,
                           const APEX_SURFACE *src, LONG sx, LONG sy, LONG sw, LONG sh,
                           const APEX_REGION *clip) {
    if (!dst || !dst->Pixels || !src || !src->Pixels) return STATUS_INVALID_PARAMETER;
    if (dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) return STATUS_INVALID_PARAMETER;
    if (sx < 0 || sy < 0 || sx + sw > (LONG)src->Width || sy + sh > (LONG)src->Height) {
        return STATUS_INVALID_PARAMETER;
    }

    GDI_RECT req = { dx, dy, dx + dw, dy + dh };
    APEX_REGION eff;
    if (clip) eff = *clip;
    else GdiRgnSetRect(&eff, 0, 0, (LONG)dst->Width, (LONG)dst->Height);
    GDI_RECT dst_bounds = { 0, 0, (LONG)dst->Width, (LONG)dst->Height };
    GdiRgnIntersectRect(&eff, &dst_bounds);
    GdiRgnIntersectRect(&eff, &req);

    for (ULONG i = 0U; i < eff.Count; ++i) {
        const GDI_RECT *c = &eff.Rects[i];
        for (LONG y = c->Top; y < c->Bottom; ++y) {
            LONG src_y = sy + (LONG)(((int64_t)(y - dy) * (int64_t)sh) / (int64_t)dh);
            src_y = clamp_long(src_y, sy, sy + sh - 1);
            uint32_t *drow = dst->Pixels + (ULONG)y * dst->StridePixels;
            const uint32_t *srow = src->Pixels + (ULONG)src_y * src->StridePixels;
            for (LONG x = c->Left; x < c->Right; ++x) {
                LONG src_x = sx + (LONG)(((int64_t)(x - dx) * (int64_t)sw) / (int64_t)dw);
                src_x = clamp_long(src_x, sx, sx + sw - 1);
                drow[x] = srow[src_x];
            }
        }
    }
    return STATUS_SUCCESS;
}

NTSTATUS GdiSurfAlphaBlend(APEX_SURFACE *dst, LONG dx, LONG dy, LONG w, LONG h,
                           const APEX_SURFACE *src, LONG sx, LONG sy,
                           uint8_t const_alpha, const APEX_REGION *clip) {
    if (!dst || !dst->Pixels || !src || !src->Pixels || w < 0 || h < 0) {
        return STATUS_INVALID_PARAMETER;
    }
    if (w == 0 || h == 0) return STATUS_SUCCESS;

    GDI_RECT req = { dx, dy, dx + w, dy + h };
    APEX_REGION eff;
    if (clip) eff = *clip;
    else GdiRgnSetRect(&eff, 0, 0, (LONG)dst->Width, (LONG)dst->Height);
    GDI_RECT dst_bounds = { 0, 0, (LONG)dst->Width, (LONG)dst->Height };
    GDI_RECT src_mapped = {
        dx - sx, dy - sy, dx - sx + (LONG)src->Width, dy - sy + (LONG)src->Height
    };
    GdiRgnIntersectRect(&eff, &dst_bounds);
    GdiRgnIntersectRect(&eff, &src_mapped);
    GdiRgnIntersectRect(&eff, &req);

    for (ULONG i = 0U; i < eff.Count; ++i) {
        const GDI_RECT *c = &eff.Rects[i];
        for (LONG y = c->Top; y < c->Bottom; ++y) {
            uint32_t *drow = dst->Pixels + (ULONG)y * dst->StridePixels;
            const uint32_t *srow = src->Pixels + (ULONG)(sy + (y - dy)) * src->StridePixels;
            for (LONG x = c->Left; x < c->Right; ++x) {
                drow[x] = blend_argb(drow[x], srow[sx + (x - dx)], const_alpha);
            }
        }
    }
    return STATUS_SUCCESS;
}

NTSTATUS GdiSurfDrawLine(APEX_SURFACE *dst, LONG x0, LONG y0, LONG x1, LONG y1,
                         uint32_t color, const APEX_REGION *clip) {
    if (!dst || !dst->Pixels) return STATUS_INVALID_PARAMETER;
    LONG dx = (x1 >= x0) ? (x1 - x0) : (x0 - x1);
    LONG sx = (x0 < x1) ? 1 : -1;
    LONG dy = -((y1 >= y0) ? (y1 - y0) : (y0 - y1));
    LONG sy = (y0 < y1) ? 1 : -1;
    LONG err = dx + dy;

    for (ULONG guard = 0U; guard < 16384U; ++guard) {
        if (x0 >= 0 && x0 < (LONG)dst->Width && y0 >= 0 && y0 < (LONG)dst->Height) {
            if (!clip || GdiRgnPtInRegion(clip, x0, y0)) {
                dst->Pixels[(ULONG)y0 * dst->StridePixels + (ULONG)x0] = color;
            }
        }
        if (x0 == x1 && y0 == y1) break;
        LONG e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
    return STATUS_SUCCESS;
}

uint32_t GdiSurfCrc32(const APEX_SURFACE *surf) {
    if (!surf || !surf->Pixels) return 0U;
    uint32_t crc = 0xFFFFFFFFU;
    for (ULONG y = 0U; y < surf->Height; ++y) {
        const uint32_t *row = surf->Pixels + y * surf->StridePixels;
        for (ULONG x = 0U; x < surf->Width; ++x) {
            uint32_t v = row[x];
            for (int b = 0; b < 4; ++b) {
                crc ^= (v & 0xFFU);
                v >>= 8;
                for (int bit = 0; bit < 8; ++bit) {
                    crc = (crc & 1U) ? ((crc >> 1) ^ 0xEDB88320U) : (crc >> 1);
                }
            }
        }
    }
    return ~crc;
}

/* ---- Dirty-Rect Tracker & Presentation ---- */

void GdiDirtyReset(APEX_DIRTY_TRACKER *dt) {
    if (!dt) return;
    dt->Count = 0U;
}

void GdiDirtyAddRect(APEX_DIRTY_TRACKER *dt, const GDI_RECT *rc, ULONG max_w, ULONG max_h) {
    if (!dt || !rc || max_w == 0U || max_h == 0U) return;
    GDI_RECT bounds = { 0, 0, (LONG)max_w, (LONG)max_h };
    GDI_RECT c;
    if (!rect_intersect(rc, &bounds, &c)) return;

    /* Coalesce if overlapping or touching an existing dirty rect */
    for (ULONG i = 0U; i < dt->Count; ++i) {
        GDI_RECT *e = &dt->Rects[i];
        if (c.Left <= e->Right && c.Right >= e->Left &&
            c.Top  <= e->Bottom && c.Bottom >= e->Top) {
            if (c.Left   < e->Left)   e->Left   = c.Left;
            if (c.Top    < e->Top)    e->Top    = c.Top;
            if (c.Right  > e->Right)  e->Right  = c.Right;
            if (c.Bottom > e->Bottom) e->Bottom = c.Bottom;
            return;
        }
    }
    if (dt->Count < APEX_MAX_DIRTY_RECTS) {
        dt->Rects[dt->Count++] = c;
    } else {
        /* Merge into slot 0 bounding box */
        GDI_RECT *e = &dt->Rects[0];
        if (c.Left   < e->Left)   e->Left   = c.Left;
        if (c.Top    < e->Top)    e->Top    = c.Top;
        if (c.Right  > e->Right)  e->Right  = c.Right;
        if (c.Bottom > e->Bottom) e->Bottom = c.Bottom;
    }
}

ULONG GdiDirtyPresent(APEX_DIRTY_TRACKER *dt, APEX_SURFACE *fb_dst, const APEX_SURFACE *back_src) {
    if (!dt || !fb_dst || !back_src || !fb_dst->Pixels || !back_src->Pixels) return 0U;
    ULONG presented = 0U;
    for (ULONG i = 0U; i < dt->Count; ++i) {
        const GDI_RECT *r = &dt->Rects[i];
        LONG w = r->Right - r->Left;
        LONG h = r->Bottom - r->Top;
        if (w <= 0 || h <= 0) continue;
        if (NT_SUCCESS(GdiSurfBitBlt(fb_dst, r->Left, r->Top, w, h,
                                     back_src, r->Left, r->Top,
                                     APEX_ROP_SRCCOPY, 0U, NULL))) {
            presented += (ULONG)w * (ULONG)h;
        }
    }
    dt->TotalPixelsPresented += presented;
    dt->PresentCalls++;
    dt->Count = 0U;
    return presented;
}

/* ---- Display Mode Enumeration & Validation ---- */

static const APEX_DISPLAY_MODE_DESC g_SupportedModes[] = {
    {  800U, 600U, 32U,  800U * 4U, 60U },
    { 1024U, 768U, 32U, 1024U * 4U, 60U },
    { 1280U, 720U, 32U, 1280U * 4U, 60U },
};

ULONG VideoEnumerateModes(APEX_DISPLAY_MODE_DESC *out_modes, ULONG max_modes) {
    ULONG total = (ULONG)(sizeof(g_SupportedModes) / sizeof(g_SupportedModes[0]));
    if (!out_modes || max_modes == 0U) return total;
    ULONG n = (total < max_modes) ? total : max_modes;
    for (ULONG i = 0U; i < n; ++i) out_modes[i] = g_SupportedModes[i];
    return n;
}

NTSTATUS VideoValidateMode(ULONG width, ULONG height, ULONG bpp, SIZE_T vram_bytes) {
    if (width == 0U || height == 0U || bpp != 32U) return STATUS_INVALID_PARAMETER;
    if (width > 3840U || height > 2160U) return STATUS_INVALID_PARAMETER;
    uint64_t need = (uint64_t)width * (uint64_t)height * 4ULL;
    if (vram_bytes > 0U && need > (uint64_t)vram_bytes) return STATUS_INSUFFICIENT_RESOURCES;
    return STATUS_SUCCESS;
}
