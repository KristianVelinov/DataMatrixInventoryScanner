#include "usb_enum.h"

#define CH_OUT            0U      /* host channel for EP0 OUT and SETUP */
#define CH_IN             1U      /* host channel for EP0 IN            */
#define DEV_ADDRESS       1U
#define STAGE_TIMEOUT_MS  500U
#define CFG_MAX           4096U
#define CONTROL_TRIES     3U

#define TOKEN_SETUP       0U
#define TOKEN_DATA        1U

static uint8_t setup[8]           __attribute__((aligned(4)));
static uint8_t dev_desc[64]       __attribute__((aligned(4)));
static uint8_t cfg[CFG_MAX + 4U]  __attribute__((aligned(4)));

static const char *stage = "";    /* where the last transfer failed */
static HCD_URBStateTypeDef last_urb;

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) { return rd16(p) | ((uint32_t)rd16(p + 2) << 16); }

static uint8_t address;    /* device address and EP0 size now in use */
static uint16_t ep0_mps;

static HAL_StatusTypeDef OpenControl(HCD_HandleTypeDef *hhcd, uint8_t addr, uint16_t mps)
{
  address = addr;
  ep0_mps = mps;
  uint8_t speed = (uint8_t)HAL_HCD_GetCurrentSpeed(hhcd);

  if (HAL_HCD_HC_Init(hhcd, CH_OUT, 0x00U, addr, speed, EP_TYPE_CTRL, mps) != HAL_OK) return HAL_ERROR;
  return HAL_HCD_HC_Init(hhcd, CH_IN, 0x80U, addr, speed, EP_TYPE_CTRL, mps);
}

static int ChannelEnabled(const HCD_HandleTypeDef *hhcd, uint8_t ch)
{
  uint32_t USBx_BASE = (uint32_t)hhcd->Instance;   /* used by USBx_HC() */
  return (USBx_HC(ch)->HCCHAR & USB_OTG_HCCHAR_CHENA) != 0U;
}

/* One stage of a control transfer, waiting until it finishes */
static HAL_StatusTypeDef Stage(HCD_HandleTypeDef *hhcd, uint8_t ch, uint8_t token,
                               uint8_t *buf, uint16_t len)
{
  uint8_t in = (ch == CH_IN) ? 1U : 0U;
  uint32_t start = HAL_GetTick();

  if (HAL_HCD_HC_SubmitRequest(hhcd, ch, in, EP_TYPE_CTRL, token, buf, len, 0U) != HAL_OK)
    return HAL_ERROR;

  while (HAL_GetTick() - start < STAGE_TIMEOUT_MS)
  {
    last_urb = HAL_HCD_HC_GetURBState(hhcd, ch);
    if (last_urb == URB_DONE) return HAL_OK;
    if (last_urb == URB_STALL || last_urb == URB_ERROR) return HAL_ERROR;

    /* IN: the HAL retries a NAK by itself. OUT: we have to resubmit. */
    if (last_urb == URB_NOTREADY && !in)
    {
      /* after a transaction error the HAL re-enables the channel itself: stop it first */
      if (ChannelEnabled(hhcd, ch)) (void)HAL_HCD_HC_Halt(hhcd, ch);
      HAL_Delay(1);
      if (HAL_HCD_HC_SubmitRequest(hhcd, ch, in, EP_TYPE_CTRL, token, buf, len, 0U) != HAL_OK)
        return HAL_ERROR;
    }
  }
  (void)HAL_HCD_HC_Halt(hhcd, ch);
  return HAL_TIMEOUT;
}

/* SETUP, optional IN data, status. All requests used here are IN or no-data. */
static HAL_StatusTypeDef ControlOnce(HCD_HandleTypeDef *hhcd, uint8_t bmRequestType, uint8_t bRequest,
                                 uint16_t wValue, uint16_t wIndex, uint8_t *data, uint16_t wLength,
                                 uint32_t *received)
{
  HAL_StatusTypeDef st;

  setup[0] = bmRequestType;
  setup[1] = bRequest;
  setup[2] = (uint8_t)wValue;   setup[3] = (uint8_t)(wValue >> 8);
  setup[4] = (uint8_t)wIndex;   setup[5] = (uint8_t)(wIndex >> 8);
  setup[6] = (uint8_t)wLength;  setup[7] = (uint8_t)(wLength >> 8);

  stage = "SETUP";
  st = Stage(hhcd, CH_OUT, TOKEN_SETUP, setup, 8U);
  if (st != HAL_OK) return st;

  if (wLength > 0U)
  {
    stage = "DATA";
    st = Stage(hhcd, CH_IN, TOKEN_DATA, data, wLength);
    if (st != HAL_OK) return st;
    if (received != NULL) *received = HAL_HCD_HC_GetXferCount(hhcd, CH_IN);
    stage = "STATUS";
    return Stage(hhcd, CH_OUT, TOKEN_DATA, setup, 0U);
  }

  stage = "STATUS";
  return Stage(hhcd, CH_IN, TOKEN_DATA, setup, 0U);
}

static uint32_t failed_tries;   /* transfers that had to be repeated */

/* A control transfer, repeated from SETUP if it fails (but not on a STALL) */
static HAL_StatusTypeDef Control(HCD_HandleTypeDef *hhcd, uint8_t bmRequestType, uint8_t bRequest,
                                 uint16_t wValue, uint16_t wIndex, uint8_t *data, uint16_t wLength,
                                 uint32_t *received)
{
  HAL_StatusTypeDef st = HAL_ERROR;

  for (uint32_t attempt = 0U; attempt < CONTROL_TRIES; attempt++)
  {
    st = ControlOnce(hhcd, bmRequestType, bRequest, wValue, wIndex, data, wLength, received);
    if (st == HAL_OK || last_urb == URB_STALL) break;
    failed_tries++;
    (void)HAL_HCD_HC_Halt(hhcd, CH_OUT);
    (void)HAL_HCD_HC_Halt(hhcd, CH_IN);
    HAL_Delay(20);
    /* reinitialise the channels, which also clears the HAL's error count */
    (void)OpenControl(hhcd, address, ep0_mps);
    hhcd->hc[CH_OUT].ErrCnt = 0U;
    hhcd->hc[CH_IN].ErrCnt = 0U;
  }
  return st;
}

static HAL_StatusTypeDef GetDescriptor(HCD_HandleTypeDef *hhcd, uint8_t type, uint8_t *buf,
                                       uint16_t len, uint32_t *received)
{
  return Control(hhcd, 0x80U, 0x06U, (uint16_t)(type << 8), 0U, buf, len, received);
}

static void PrintFrame(const uint8_t *d, USB_LogFn log)
{
  uint32_t interval = rd32(d + 21);   /* default, in units of 100 ns */

  log("UVC", "    frame %u: %ux%u, max %lu bytes, default %lu fps",
      d[3], rd16(d + 5), rd16(d + 7), (unsigned long)rd32(d + 17),
      (unsigned long)(interval ? 10000000UL / interval : 0UL));
}

static void ParseConfig(const uint8_t *p, uint32_t total, USB_LogFn log)
{
  uint8_t itf = 0, alt = 0, cls = 0, sub = 0;
  uint32_t i = 0;

  while (i + 2U <= total)
  {
    const uint8_t *d = p + i;
    uint8_t len = d[0];
    if (len < 2U || i + len > total) break;

    if (d[1] == 0x04U && len >= 9U)                       /* interface */
    {
      itf = d[2]; alt = d[3]; cls = d[5]; sub = d[6];
      if (alt == 0U)
        log("UVC", "Interface %u: class 0x%02X, subclass 0x%02X%s", itf, cls, sub,
            (cls != 0x0EU) ? "" : (sub == 1U) ? " (video control)" :
            (sub == 2U) ? " (video streaming)" : "");
    }
    else if (d[1] == 0x24U && cls == 0x0EU && sub == 2U)  /* video streaming */
    {
      if (d[2] == 0x04U && len >= 27U)
        log("UVC", "  format %u: uncompressed %c%c%c%c, %u bits/pixel, %u frame size(s)",
            d[3], d[5], d[6], d[7], d[8], d[21], d[4]);
      else if (d[2] == 0x06U && len >= 11U)
        log("UVC", "  format %u: MJPEG, %u frame size(s)", d[3], d[4]);
      else if ((d[2] == 0x05U || d[2] == 0x07U) && len >= 26U)
        PrintFrame(d, log);
    }
    else if (d[1] == 0x05U && len >= 7U && cls == 0x0EU && sub == 2U)  /* endpoint */
    {
      static const char *const types[] = { "control", "isochronous", "bulk", "interrupt" };
      uint16_t w = rd16(d + 4);

      log("UVC", "  alt %u: EP 0x%02X %s, %u bytes x %u per microframe",
          alt, d[2], types[d[3] & 3U], w & 0x7FFU, ((w >> 11) & 3U) + 1U);
    }
    i += len;
  }
}

static HAL_StatusTypeDef Failed(USB_LogFn log, const char *what, HAL_StatusTypeDef st)
{
  log("ENUM", "FAILED: %s, %s stage, status %d, URB state %d", what, stage, (int)st, (int)last_urb);
  return st;
}

HAL_StatusTypeDef USB_Enumerate(HCD_HandleTypeDef *hhcd, USB_LogFn log)
{
  HAL_StatusTypeDef st;
  uint32_t got = 0;
  uint16_t mps, total;

  HAL_Delay(200);                                  /* let the camera settle */
  failed_tries = 0U;

  if (OpenControl(hhcd, 0U, 64U) != HAL_OK) return Failed(log, "open EP0", HAL_ERROR);

  st = GetDescriptor(hhcd, 1U, dev_desc, 8U, &got);
  if (st != HAL_OK) return Failed(log, "device descriptor (8 bytes)", st);
  mps = dev_desc[7];
  log("ENUM", "EP0 packet size %u", mps);

  st = Control(hhcd, 0x00U, 0x05U, DEV_ADDRESS, 0U, NULL, 0U, NULL);
  if (st != HAL_OK) return Failed(log, "SET_ADDRESS", st);
  HAL_Delay(10);
  if (OpenControl(hhcd, DEV_ADDRESS, mps) != HAL_OK) return Failed(log, "reopen EP0", HAL_ERROR);

  st = GetDescriptor(hhcd, 1U, dev_desc, 18U, &got);
  if (st != HAL_OK) return Failed(log, "device descriptor", st);
  log("ENUM", "VID:PID %04X:%04X, class 0x%02X, USB %X.%02X", rd16(dev_desc + 8),
      rd16(dev_desc + 10), dev_desc[4], dev_desc[3], dev_desc[2]);

  st = GetDescriptor(hhcd, 2U, cfg, 9U, &got);
  if (st != HAL_OK) return Failed(log, "config header", st);
  total = rd16(cfg + 2);
  log("ENUM", "Config descriptor: %u bytes", total);
  if (total > CFG_MAX)
  {
    log("ENUM", "Larger than the %u byte buffer, reading only the start", CFG_MAX);
    total = CFG_MAX;
  }

  st = GetDescriptor(hhcd, 2U, cfg, total, &got);
  if (st != HAL_OK) return Failed(log, "config descriptor", st);
  log("ENUM", "Read %lu bytes", (unsigned long)got);

  ParseConfig(cfg, got, log);
  log("ENUM", "Done, %lu transfer(s) had to be repeated", (unsigned long)failed_tries);
  return HAL_OK;
}