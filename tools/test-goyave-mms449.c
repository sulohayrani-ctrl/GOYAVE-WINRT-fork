/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <assert.h>
#include "../SC8830Pkg/Drivers/GoyaveTouchDxe/GoyaveTouchDxe.c"
static UINT32 Commands[128];
static UINTN CommandCount;
static UINTN DataIndex;
static UINT32 Reply;
static const UINT8 Replies[] = {
  0x00, 0x04, 0x58, 0x02, 16, 10, 0,             // 1024x600 capability
  12, 0xc1, 0x12, 0x23, 0x34, 7, 12,              // packet + screen contact
  0x81, 0, 0, 0, 0, 0,                            // continuation: capacitive key
  6, 0x41, 0x12, 0x23, 0x34, 7, 12,               // one release
  0x20, 0x03, 0xe0, 0x01, 16, 10, 0,              // non-native 800x480 geometry
  0xa0,                                          // MIP ready code
#ifdef GOYAVE_SM_T116_1GB
  0, 0, 0, 0, 0, 0, 0, 0xa0,                    // no geometry, valid ready code
  0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff,           // no geometry or valid controller identity
#endif
  0x58, 0x02, 0x00, 0x04, 18, 30, 0,             // SM-T116 portrait geometry
  6, 0xc1, 0x10, 0x40, 0x2c, 7, 12             // contact at raw X=64, Y=300
};
UINT32 EFIAPI MmioRead32 (UINTN Address) {
  return Address == I2C1_BASE + I2C_CTL ? I2CCTL_INT : Reply;
}
UINT32 EFIAPI MmioWrite32 (UINTN Address, UINT32 Value) {
  assert (Address == I2C1_BASE + I2C_CMD);
  if (Value & I2C_CMD_INT_ACK) {
    return Value;
  }
  assert (CommandCount < ARRAY_SIZE (Commands));
  Commands[CommandCount++] = Value;
  Reply = 0;
  if (Value & I2C_CMD_READ) {
    assert (DataIndex < sizeof (Replies));
    Reply = (UINT32)Replies[DataIndex++] << 8;
  }
  return Value;
}
UINTN EFIAPI MicroSecondDelay (UINTN Delay) { assert (0); return Delay; }
int main (void) {
  TOUCH_POINT Point;
  assert (ProbeMelfas () && mMms449);
  assert (Commands[1] == (0x0100 | I2C_CMD_WRITE));
  assert (Commands[2] == (0x1000 | I2C_CMD_WRITE));
  assert (CommandCount == 11);
  mAddress = MMS_ADDR;
  assert (ReadTouch (&Point) == TouchContact && Point.X == 0x223 && Point.Y == 0x134);
  assert (Commands[12] == (0x0200 | I2C_CMD_WRITE));
  assert (Commands[13] == (0x1000 | I2C_CMD_WRITE));
  assert (Commands[22] == ((MMS_ADDR << 9) | BIT8 | I2C_CMD_START | I2C_CMD_WRITE));
  assert (ReadTouch (&Point) == TouchRelease);
  mMms449 = FALSE;
  assert (ProbeMelfas () && mMms449 && mReadyCode == 0xa0);
  assert (mMmsMaxX == 799 && mMmsMaxY == 479 && !mGeometryFromDt);
#ifdef GOYAVE_SM_T116_1GB
  mMms449 = FALSE;
  assert (ProbeMelfas () && mMms449 && mGeometryFromDt);
  assert (mMmsMaxX == TOUCH_MAX_X && mMmsMaxY == TOUCH_MAX_Y);
  mMms449 = FALSE;
  assert (!ProbeMelfas () && !mMms449 && !mGeometryFromDt);
#endif
  mMms449 = FALSE;
  UINTN PortraitProbeStart = DataIndex;
  assert (ProbeMelfas () && mMms449 && !mGeometryFromDt);
  assert (DataIndex == PortraitProbeStart + 7); // No ready-status gate for the known panel.
  assert (mRawWidth == 600 && mRawHeight == 1024 && mNodesX == 18 && mNodesY == 30);
  assert (mMmsMaxX == 599 && mMmsMaxY == 1023);
  assert (ReadTouch (&Point) == TouchContact && Point.X == 300 && Point.Y == 535);
  assert (DataIndex == sizeof (Replies));
  return 0;
}
