/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef GOYAVE_FRAMEBUFFER_HANDOFF_H
#define GOYAVE_FRAMEBUFFER_HANDOFF_H

typedef struct {
  BOOLEAN GraphicsOwnsDisplay;
  BOOLEAN Bgrx;
} GOYAVE_FRAMEBUFFER_HANDOFF;

// Separate scanout inside the first DT display reservation. Preserve the
// stock scanout contents so a failed switch can restore it immediately.
#define GOYAVE_BGRX_OFFSET    0x00200000U
#define GOYAVE_DISPLAY_RESERVE_SIZE 0x00708000U

#endif
