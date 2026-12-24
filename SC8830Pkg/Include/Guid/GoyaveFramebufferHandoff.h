/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef GOYAVE_FRAMEBUFFER_HANDOFF_H
#define GOYAVE_FRAMEBUFFER_HANDOFF_H

typedef enum {
  GoyaveBgrxDisabled,
  GoyaveBgrxConfigFailed,
  GoyaveBgrxPipeline,
  GoyaveBgrxAddress,
  GoyaveBgrxGeometry,
  GoyaveBgrxLayer,
  GoyaveBgrxTimeout,
  GoyaveBgrxActive,
  GoyaveBgrxRestoreFailed
} GOYAVE_BGRX_RESULT;

typedef struct {
  BOOLEAN GraphicsOwnsDisplay;
  BOOLEAN Bgrx;
  UINT8 BgrxResult;
  BOOLEAN ConfirmedByIrq;
  UINT32 ActiveBase;
  UINT32 ProgrammedBase;
  UINT32 ShadowBase;
  UINT32 TrialShadow;
  UINT32 TrialLayer;
  UINT32 TrialIrq;
} GOYAVE_FRAMEBUFFER_HANDOFF;

// Separate scanout inside the first DT display reservation. Preserve the
// stock scanout contents so a failed switch can restore it immediately.
#define GOYAVE_BGRX_OFFSET    0x00200000U
#define GOYAVE_DISPLAY_RESERVE_SIZE 0x00708000U

#endif
