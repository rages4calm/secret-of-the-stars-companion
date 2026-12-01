/* Renderer-owned side columns for original standard field resources.
 * The beam driver remains the sole raster/HDMA owner. Its observer receives
 * each already drawn original line; only a private PPU copy is drawn again. */
#include "foundation_wide.h"
#include "foundation_field.h"
#include "foundation_hd_ui.h"
#include "foundation_wide_actors.h"
#include "foundation_battle_wide.h"
#include "common_rtl.h"
#include "beam_frame_driver.h"
#include "snes/ppu.h"
#include "snes/snes.h"
#include "snes/cart.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern Ppu *g_ppu;
extern Snes *g_snes;
static int active;
static Ppu picture;
static uint16_t shadow[0x8000];
/* The private tile picture follows actual VRAM. A full 64 KB copy is needed
 * only when VRAM was written since the last copy (vramWriteCount covers the
 * ports, the 16-bit fast path and state loads); otherwise only the words a
 * line reconstructed are restored, so each line still starts from real VRAM. */
static uint32_t shadow_write_count;
static int shadow_valid;
static uint16_t shadow_dirty[512];
static unsigned shadow_dirty_count;
static int shadow_dirty_overflow, shadow_battle_page;
static uint32_t scratch[400 * 224];
static uint32_t actor_baseline[144];
static unsigned accepted, rejected, tile_mismatches, pixel_mismatches;
static unsigned stale_margin_words;
static unsigned title_lines, battle_lines, title_scroll_min, title_scroll_max;
static FILE *trace;
static int trace_checked;

static int signed_word(unsigned offset) {
    return (int16_t)(g_ram[offset] | g_ram[offset + 1] << 8);
}
static int floor8(int x) { return x >= 0 ? x / 8 : -((-x + 7) / 8); }
static unsigned slot(int x, int y, unsigned base) {
    unsigned tx = (unsigned)floor8(x) & 63, ty = (unsigned)floor8(y) & 31;
    return base + (tx & 31) + ty * 32 + (tx >= 32 ? 1024 : 0);
}

void FoundationWideReset(void) {
    active = 0;
    FoundationFieldReset();
    FoundationWideActorsReset();
    FoundationBattleWideReset();
}

int FoundationWideWidth(int requested) {
    /* Keep one canvas through fades, menus and transitions. A resource that
     * cannot expand still receives authentic centered scanout and blank sides. */
    active = requested && g_ppu;
    return active ? 400 : 256;
}

static void sync_shadow(const Ppu *ppu) {
    if (!shadow_valid || shadow_dirty_overflow || ppu->vramWriteCount != shadow_write_count) {
        memcpy(shadow, ppu->vram, sizeof(shadow));
        shadow_write_count = ppu->vramWriteCount; shadow_valid = 1;
    } else {
        for (unsigned i = 0; i < shadow_dirty_count; ++i)
            shadow[shadow_dirty[i]] = ppu->vram[shadow_dirty[i]];
        /* Battle scenery may replace words of the second BG2 map page only. */
        if (shadow_battle_page)
            memcpy(shadow + 0x5800 + 1024, ppu->vram + 0x5800 + 1024, 1024 * sizeof(uint16_t));
    }
    shadow_dirty_count = 0; shadow_dirty_overflow = shadow_battle_page = 0;
}

static void set_shadow(unsigned at, uint16_t word) {
    if (shadow[at] == word) return;
    if (shadow_dirty_count < sizeof(shadow_dirty) / sizeof(shadow_dirty[0]))
        shadow_dirty[shadow_dirty_count++] = (uint16_t)at;
    else shadow_dirty_overflow = 1;
    shadow[at] = word;
}

static int title_eligible(const Ppu *ppu) {
    return ppu && g_snes && g_snes->cart &&
        FoundationFieldBind(g_rom, g_snes->cart->romImageSize) &&
        g_ram[0x20] == 0 && (g_ram[0x40e] | g_ram[0x40f] << 8) == 13 && !g_ram[0x105c] &&
        ppu->inidisp <= 15 && ppu->bgmode == 1 && !ppu->mosaic && !ppu->setini &&
        ppu->bgXsc[0] == 0x49 && ppu->bgXsc[1] == 0x59 && ppu->bgXsc[2] == 0x51 &&
        ppu->bgTileAdr == 0x0466 && ppu->screenEnabled[0] == 0x13 && !ppu->screenEnabled[1] &&
        !ppu->windowsel && !ppu->cgadsub && !ppu->cgwsel &&
        ppu->hScroll[0] == 256 && !ppu->vScroll[0] && !ppu->vScroll[1];
}

static void clone_line(const Ppu *ppu, unsigned mask) {
    /* Copy the line's registers and OAM/CGRAM, not the 115 KB Mode 2 capture
     * planes or the 64 KB VRAM: the private picture renders tiles from
     * shadow through renderVram and never captures. */
    const size_t capture = offsetof(Ppu, wsMode2Capture);
    const size_t after_capture = offsetof(Ppu, wsMode2Bg1Palette) + sizeof(ppu->wsMode2Bg1Palette);
    memcpy(&picture, ppu, capture);
    memcpy((uint8_t *)&picture + after_capture, (const uint8_t *)ppu + after_capture,
           offsetof(Ppu, vram) - after_capture);
    picture.wsMode2CaptureLayer = 0;
    if (!(picture.mosaic & 0xf0)) picture.mosaic = 0;
    picture.renderBuffer = (uint8_t *)scratch;
    picture.renderPitch = 400 * 4;
    picture.renderVram = shadow;
    memset(picture.overlayRenderBuffer, 0, sizeof(picture.overlayRenderBuffer));
    picture.mode7Hd.pixels = NULL;
    picture.extraObjects = NULL; picture.extraObjectCount = 0;
    picture.widescreenLineEnhancer = NULL;
    PpuSetExtraSideSpace(&picture, 72, 72, 0);
    PpuSetWidescreenLayerMask(&picture, mask);
    uint8_t no_hints[16] = {0};
    PpuWsSetOamLeftHints(&picture, no_hints);
    PpuWsSetOamRightHints(&picture, no_hints);
    picture.wsOamMotionGraceOn = 0;
}

static int accept_line(const Ppu *ppu, unsigned line) {
    ppu_runLine(&picture, (int)line);
    const uint8_t *row = ppu->renderBuffer + (line - 1) * ppu->renderPitch;
    const uint8_t *candidate = (uint8_t *)&scratch[(line - 1) * 400];
    if (memcmp(candidate + 72 * 4, row + 72 * 4, 256 * 4)) {
        ++pixel_mismatches; ++rejected; return 0;
    }
    return 1;
}

static void publish_line(const Ppu *ppu, unsigned line) {
    uint8_t *row = ppu->renderBuffer + (line - 1) * ppu->renderPitch;
    const uint8_t *candidate = (uint8_t *)&scratch[(line - 1) * 400];
    memcpy(row, candidate, 72 * 4);
    memcpy(row + 328 * 4, candidate + 328 * 4, 72 * 4);
    ++accepted;
}

static void finish_battle_shake_edge(const Ppu *ppu, unsigned line) {
    /* Original screen shake exposes the empty second BG2 page at the old
     * viewport edge. In a wider picture that gap is internal. Fill only an
     * actual backdrop-owned pixel with actual extended BG2 coverage; never
     * repaint a BG1/BG3/OBJ pixel, or infer ownership from its RGB color.
     * Mosaic's displaced sample grid retains the guarded original center. */
    if (PPU_mosaicEnabled(ppu, 1) && (ppu->mosaic & 0xf0)) return;
    int scroll = ppu->hScroll[1] & 511;
    if (scroll >= 256) scroll -= 512;
    if (!scroll) return;
    ppu_runLine(&picture, (int)line);
    uint32_t *row = (uint32_t *)(ppu->renderBuffer + (line-1)*ppu->renderPitch);
    const uint32_t *candidate = &scratch[(line-1)*400];
    for (int x = 0; x < 256; ++x) {
        if (x + scroll >= 0 && x + scroll < 256) continue;
        unsigned index = (unsigned)(x + kPpuExtraLeftRight);
        if (((ppu->bgBuffers[0].data[index] >> 8) & 15) == 5 &&
            ((picture.bgBuffers[0].data[index] >> 8) & 15) == 1)
            row[x+72] = candidate[x+72];
    }
}

static void clear_margins(Ppu *ppu) {
    for (unsigned y = 0; y < 224; ++y) {
        uint8_t *row = ppu->renderBuffer + y * ppu->renderPitch;
        memset(row, 0, 72 * 4);
        memset(row + 328 * 4, 0, 72 * 4);
    }
}

static void draw_line(const Ppu *ppu, unsigned line, void *unused) {
    (void)unused;
    FoundationHdUiObserve(ppu, line, NULL);
    /* Forced blank and zero brightness make the actual entire scanline black,
     * including during partially loaded scenes. No asset inference is needed.
     * Keep those authentic black margins without rejecting other live rows. */
    if (PPU_forcedBlank(ppu) || !PPU_brightness(ppu)) { ++accepted; return; }
    if (ppu->setini || !(ppu->renderFlags & kPpuRenderFlags_NewRenderer)) {
        ++rejected; return;
    }
    sync_shadow(ppu);
    if (title_eligible(ppu) || FoundationBattleWideEligible(ppu)) {
        int title = title_eligible(ppu);
        shadow_battle_page = !title;
        clone_line(ppu, 2);
        if (!title && !FoundationBattleWidePrepareLine(ppu, line, &picture, shadow)) {
            ++rejected; return;
        }
        if (!accept_line(ppu, line)) return;
        if (!title && !FoundationBattleWidePrepareMargins(ppu, line, &picture, shadow)) {
            ++rejected; return;
        }
        if (!title) finish_battle_shake_edge(ppu, line);
        /* The title's original 512px panorama and explicitly composed battle
         * scenery extend BG2. Logos, enemies, commands and OBJ remain centered. */
        picture.screenEnabled[0] &= ~16u; picture.screenEnabled[1] &= ~16u;
        ppu_runLine(&picture, (int)line);
        publish_line(ppu, line);
        if (title) {
            ++title_lines;
            if (ppu->hScroll[1] < title_scroll_min) title_scroll_min = ppu->hScroll[1];
            if (ppu->hScroll[1] > title_scroll_max) title_scroll_max = ppu->hScroll[1];
        } else ++battle_lines;
        return;
    }
    if (!FoundationFieldSceneEligible(ppu)) { ++rejected; return; }
    /* Current VRAM supplies every character, including animated tiles. Only
     * private BG1/BG2 tilemap words are reconstructed from the full map. */
    for (int layer = 0; layer < 2; ++layer) {
        if (!FoundationFieldLayerActive(layer)) {
            /* The inactive overworld secondary producer leaves an authentic
             * uniform plane. Retain it; never decode its unused map pointer. */
            unsigned base = layer ? 0x5800 : 0x4800;
            for (unsigned i = 1; i < 2048; ++i)
                if (ppu->vram[base + i] != ppu->vram[base]) { ++rejected; return; }
            continue;
        }
        int cx = signed_word(0x2ad + layer * 4);
        int cy = signed_word(0x2af + layer * 4);
        /* Preparation precedes replay of the field's scroll journal. Unwrap
         * the actual line's ten-bit scroll around the signed world camera,
         * so an in-flight one-pixel move never collapses the viewport. */
        cx += ((ppu->hScroll[layer] - (cx & 1023) + 512) & 1023) - 512;
        cy += ((ppu->vScroll[layer] - (cy & 1023) + 512) & 1023) - 512;
        /* Preserve all word/pixel gates; only the strict completed parked
         * packet may supply its authenticated original full primary raster. */
        if (layer == 0) {
            int full_x,full_y;
            if (FoundationWideActorsPeriodicRaster(ppu,&full_x,&full_y)) {
                cx=full_x; cy=full_y;
            }
        }
        /* The original line renderer has already refreshed mosaicModulo for the
         * current raster MOSAIC register. Each BG chooses its own enabled bit;
         * reconstruct exactly the row it samples, not the visible output row. */
        int sample_y = PPU_mosaicEnabled(ppu, layer) ? ppu->mosaicModulo[line] : (int)line;
        int wy = cy + sample_y;
        unsigned base = layer ? 0x5800 : 0x4800;
        int first = floor8(cx - 72), last = floor8(cx + 327);
        int center_first = floor8(cx), center_last = floor8(cx + 255);
        for (int tx = first; tx <= last; ++tx) {
            uint16_t word;
            if (!FoundationFieldResolve(layer, tx * 8, wy, &word)) { ++rejected; return; }
            unsigned at = slot(tx * 8, wy, base);
            if (tx >= center_first && tx <= center_last) {
                if (word != ppu->vram[at]) { ++tile_mismatches; ++rejected; return; }
            } else if (word != ppu->vram[at]) ++stale_margin_words;
            set_shadow(at, word);
        }
    }
    clone_line(ppu, 3);
    if (!accept_line(ppu, line)) return;
    uint8_t *candidate = (uint8_t *)&scratch[(line - 1) * 400];
    /* The terrain-only picture remains the fallback. Only exact packet-bound
     * regular actor metadata can request an additional private line pass. */
    picture.screenEnabled[0] &= ~16u;
    picture.screenEnabled[1] &= ~16u;
    ppu_runLine(&picture, (int)line);
    if (FoundationWideActorsPrepareLine(ppu, line, &picture)) {
        memcpy(actor_baseline, candidate, 72 * 4);
        memcpy(actor_baseline + 72, candidate + 328 * 4, 72 * 4);
        ppu_runLine(&picture, (int)line);
        unsigned changed = 0;
        for (unsigned x = 0; x < 72; ++x) {
            changed += ((uint32_t *)candidate)[x] != actor_baseline[x];
            changed += ((uint32_t *)candidate)[328 + x] != actor_baseline[72 + x];
        }
        FoundationWideActorsDrawResult(changed);
    }
    publish_line(ppu, line);
}

void FoundationWideDrawFrame(void) {
    FoundationHdUiBeginFrame();
    FoundationWideActorsBeginDraw();
    if (!active || !g_ppu || g_ppu->extraLeftRight != 72 || g_ppu->renderPitch != 1600) {
        if (FoundationHdUiEnabled())
            snes_beam_frame_driver_draw_ppu_frame_observed(FoundationHdUiObserve, NULL);
        else snes_beam_frame_driver_draw_ppu_frame();
        FoundationWideActorsEndDraw();
        return;
    }
    accepted = rejected = tile_mismatches = pixel_mismatches = stale_margin_words = 0;
    title_lines = battle_lines = title_scroll_max = 0; title_scroll_min = 1024;
    /* Keep the guest raster's viewport authentic, within the host's centering
     * budget. This also preserves original sprite evaluation/overflow flags. */
    PpuSetExtraSideSpace(g_ppu, 0, 0, 0);
    clear_margins(g_ppu);
    shadow_valid = 0;
    snes_beam_frame_driver_draw_ppu_frame_observed(draw_line, NULL);
    /* Refuse the whole side picture if any line violates the checked contract;
     * never publish a mixture of stale ring columns and reconstructed terrain. */
    if (rejected) clear_margins(g_ppu);
    FoundationWideActorsEndDraw();
    if (!trace_checked) {
        const char *path = getenv("SNESRECOMP_FOUNDATION_FIELD_TRACE");
        if (path) trace = fopen(path, "w");
        if (trace) fputs("frame,accepted_lines,rejected_lines,tile_mismatches,pixel_mismatches,stale_margin_words,camera_x,camera_y,scene,kind,title_lines,battle_lines,title_bg2_min_hscroll,title_bg2_max_hscroll\n", trace);
        trace_checked = 1;
    }
    if (trace) {
        int kind = title_eligible(g_ppu) ? 2 : FoundationBattleWideEligible(g_ppu) ? 3 : FoundationFieldSceneEligible(g_ppu) ? 1 : 0;
        fprintf(trace, "%u,%u,%u,%u,%u,%u,%d,%d,%u,%d,%u,%u,%u,%u\n", snes_frame_counter, accepted,
                rejected, tile_mismatches, pixel_mismatches, stale_margin_words,
                signed_word(0x2ad), signed_word(0x2af), (unsigned)(g_ram[0x40e] | g_ram[0x40f] << 8), kind,
                title_lines, battle_lines, title_scroll_min, title_scroll_max);
        fflush(trace);
    }
}
