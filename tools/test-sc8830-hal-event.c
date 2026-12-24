/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "../WindowsHal/Sc8830Timer/EventTimer.h"

typedef struct {
  uint32_t offset;
  uint32_t value;
} WRITE;

typedef struct {
  WRITE writes[32];
  unsigned count;
  unsigned reads;
  unsigned busy_reads;
} DEVICE;

static uint32_t Read(void *context, uint32_t offset)
{
  DEVICE *device = context;
  assert(offset == 0x0c);
  device->reads++;
  if (device->busy_reads != 0) {
    device->busy_reads--;
    return 0x10;
  }
  return 0;
}

static void Write(void *context, uint32_t offset, uint32_t value)
{
  DEVICE *device = context;
  assert(device->count < sizeof(device->writes) / sizeof(device->writes[0]));
  device->writes[device->count++] = (WRITE){offset, value};
}

static void ExpectWrite(DEVICE *device, unsigned index, uint32_t offset, uint32_t value)
{
  assert(index < device->count);
  assert(device->writes[index].offset == offset && device->writes[index].value == value);
}

int main(void)
{
  DEVICE dev = {0};
  SC8830_EVENT_TIMER timer = {&dev, Read, Write, 0};

  assert(Sc8830EventArm(&timer, Sc8830OneShot, 0) == Sc8830TimerInvalid);
  assert(Sc8830EventArm(&timer, Sc8830OneShot, UINT64_C(0x100000000)) == Sc8830TimerInvalid);
  assert(Sc8830EventArm(&timer, (SC8830_TIMER_MODE)2, 10) == Sc8830TimerInvalid);
  assert(Sc8830EventArm(0, Sc8830OneShot, 10) == Sc8830TimerInvalid);
  assert(dev.count == 0 && dev.reads == 0);

  dev.busy_reads = 2;
  assert(Sc8830EventArm(&timer, Sc8830OneShot, 32768) == Sc8830TimerOk);
  assert(dev.reads == 3 && dev.count == 5 && timer.armed);
  ExpectWrite(&dev, 0, 0x08, 0);
  ExpectWrite(&dev, 1, 0x0c, 8);
  ExpectWrite(&dev, 2, 0x00, 32768);
  ExpectWrite(&dev, 3, 0x0c, 1);
  ExpectWrite(&dev, 4, 0x08, 0x80);
  assert(Sc8830EventAcknowledge(&timer) == Sc8830TimerOk);
  ExpectWrite(&dev, 5, 0x0c, 9);
  assert(dev.reads == 4);

  dev.busy_reads = 4096;
  assert(Sc8830EventArm(&timer, Sc8830Periodic, 123) == Sc8830TimerBusy);
  assert(dev.count == 6 && timer.armed);
  assert(Sc8830EventStop(&timer) == Sc8830TimerOk);
  assert(!timer.armed && dev.count == 8);
  ExpectWrite(&dev, 6, 0x08, 0);
  ExpectWrite(&dev, 7, 0x0c, 8);
  assert(Sc8830EventAcknowledge(&timer) == Sc8830TimerOk);
  ExpectWrite(&dev, 8, 0x0c, 8);

  memset(&dev, 0, sizeof(dev));
  assert(Sc8830EventArm(&timer, Sc8830Periodic, UINT32_MAX) == Sc8830TimerOk);
  ExpectWrite(&dev, 2, 0x00, UINT32_MAX);
  ExpectWrite(&dev, 4, 0x08, 0xc0);
  assert(Sc8830EventStop(&timer) == Sc8830TimerOk);
  timer.read32 = 0;
  assert(Sc8830EventStop(&timer) == Sc8830TimerInvalid);
  assert(Sc8830EventAcknowledge(&timer) == Sc8830TimerInvalid);
  return 0;
}
