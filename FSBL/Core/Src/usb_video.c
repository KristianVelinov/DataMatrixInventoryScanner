#include "usb_video.h"

#define IMG_W          320U
#define IMG_H          240U
#define PIXELS         (IMG_W * IMG_H)
#define FRAME_BYTES    (PIXELS * 2U)     /* YUY2: Y U Y V, 2 bytes per pixel      */
#define INTERVAL       2000000U          /* 200 ms in 100 ns units = 5 fps        */
#define SKIP_FRAMES    5U                /* let the camera's auto exposure settle */
#define TIMEOUT_MS     10000U
#define STALL_MS       10U               /* no channel event for this long        */
#define CH_VIDEO       2U

static uint8_t gray[PIXELS];
/* two buffers: one is being filled by USB while the other is being processed.
   32-byte aligned = one cache line                                            */
static uint8_t packet[2][1024U + 32U] __attribute__((aligned(32)));
static uint32_t filling;                 /* buffer given to the USB channel */
static volatile uint32_t longest_cycles; /* slowest packet handling seen    */
static uint8_t probe[48] __attribute__((aligned(4)));
static uint16_t packet_size;

/* shared with the USB interrupt */
static volatile uint8_t streaming, done;
static volatile uint32_t events, errors, with_data, good, bad, last_bad;

static uint8_t have_fid, last_fid, collecting, corrupted;
static uint32_t count;                   /* payload bytes of the current frame */

/* ---- frame assembly (runs in the interrupt) ---------------------------- */
static void FinishFrame(void)
{
  collecting = 0U;
  if (count == FRAME_BYTES && !corrupted)
  {
    good++;
    if (good > SKIP_FRAMES) done = 1U;
  }
  else
  {
    bad++;
    last_bad = count;
  }
}

__attribute__((optimize("O2")))
static void HandlePacket(const uint8_t *p, uint32_t n)
{
  uint8_t header, info, fid, new_frame;

  if (done || n < 2U) return;              /* nothing sent this microframe */
  header = p[0];
  info = p[1];
  if (header < 2U || header > n) return;

  fid = info & 1U;                         /* toggles with every frame */
  new_frame = (uint8_t)(have_fid && fid != last_fid);
  have_fid = 1U;
  last_fid = fid;

  if (collecting && new_frame) FinishFrame();      /* ended without an EOF bit */
  if (done) return;
  if (!collecting)
  {
    if (!new_frame) return;                        /* wait for a frame start */
    collecting = 1U;
    corrupted = 0U;
    count = 0U;
  }

  if (info & 0x40U) corrupted = 1U;                /* camera reports an error */

  /* copy only the Y bytes: the even positions of the YUY2 stream */
  {
    const uint8_t *src = p + header;
    uint32_t len = n - header;
    uint32_t room = (count < FRAME_BYTES) ? FRAME_BYTES - count : 0U;
    uint32_t use = (len < room) ? len : room;
    uint8_t *dst = &gray[(count + 1U) / 2U];

    for (uint32_t i = count & 1U; i < use; i += 2U) *dst++ = src[i];
    count += len;
  }
  if (info & 0x02U) FinishFrame();                 /* end of frame */
}

static void Submit(HCD_HandleTypeDef *hhcd)
{
  (void)HAL_HCD_HC_SubmitRequest(hhcd, CH_VIDEO, 1U, EP_TYPE_ISOC, 1U, packet[filling], packet_size, 0U);
}

/* The HAL calls this from the USB interrupt each time a channel finishes */
void HAL_HCD_HC_NotifyURBChange_Callback(HCD_HandleTypeDef *hhcd, uint8_t chnum,
                                         HCD_URBStateTypeDef urb_state)
{
  if (chnum != CH_VIDEO || !streaming) return;

  events++;
  if (urb_state == URB_DONE)
  {
    const uint8_t *full = packet[filling];
    uint32_t n = HAL_HCD_HC_GetXferCount(hhcd, CH_VIDEO);
    uint32_t t0, spent;

    /* ask for the next microframe first, then process what just arrived */
    filling ^= 1U;
    Submit(hhcd);

    t0 = DWT->CYCCNT;
    if (n > 0U) with_data++;
    HandlePacket(full, n);
    spent = DWT->CYCCNT - t0;
    if (spent > longest_cycles) longest_cycles = spent;
  }
  else
  {
    errors++;
    Submit(hhcd);
  }
}

/* ---- setup and capture -------------------------------------------------- */
static HAL_StatusTypeDef Failed(USB_LogFn log, const char *what, HAL_StatusTypeDef st)
{
  log("CAM", "FAILED: %s (status %d)", what, (int)st);
  return st;
}

static uint32_t rd32(const uint8_t *p)
{
  return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void SendImage(UART_HandleTypeDef *uart, USB_LogFn log)
{
  uint32_t sum = 0U, min = 255U, max = 0U;

  for (uint32_t i = 0U; i < PIXELS; i++)
  {
    sum += gray[i];
    if (gray[i] < min) min = gray[i];
    if (gray[i] > max) max = gray[i];
  }
  log("CAM", "Brightness: min %lu, max %lu, average %lu", (unsigned long)min,
      (unsigned long)max, (unsigned long)(sum / PIXELS));

  log("IMG", "BEGIN %u %u %lu", IMG_W, IMG_H, (unsigned long)PIXELS);
  for (uint32_t row = 0U; row < IMG_H; row++)
    (void)HAL_UART_Transmit(uart, &gray[row * IMG_W], IMG_W, 1000U);
  log("IMG", "END %lu", (unsigned long)sum);
}

HAL_StatusTypeDef USB_Video_Snapshot(HCD_HandleTypeDef *hhcd, UART_HandleTypeDef *uart, USB_LogFn log)
{
  const USB_Camera *cam = USB_GetCamera();
  const USB_Mode *mode = NULL;
  const USB_Alt *alt = NULL;
  uint16_t len = (cam->uvc_version >= 0x0150U) ? 48U : (cam->uvc_version >= 0x0110U) ? 34U : 26U;
  uint32_t payload, start, seen, seen_at, restarts = 0U, elapsed;
  HAL_StatusTypeDef st;

  for (uint32_t i = 0U; i < cam->mode_count; i++)
    if (cam->modes[i].width == IMG_W && cam->modes[i].height == IMG_H) mode = &cam->modes[i];
  if (mode == NULL) return Failed(log, "camera has no 320x240 YUY2 mode", HAL_ERROR);

  /* negotiate: propose (probe), read the camera's answer, then confirm (commit) */
  for (uint32_t i = 0U; i < sizeof probe; i++) probe[i] = 0U;
  probe[0] = 1U;                                   /* keep the frame interval */
  probe[2] = mode->format;
  probe[3] = mode->frame;
  for (uint32_t i = 0U; i < 4U; i++) probe[4U + i] = (uint8_t)(INTERVAL >> (8U * i));

  st = USB_Control(hhcd, 0x21U, 0x01U, 0x0100U, cam->vs_interface, probe, len);
  if (st != HAL_OK) return Failed(log, "probe SET_CUR", st);
  st = USB_Control(hhcd, 0xA1U, 0x81U, 0x0100U, cam->vs_interface, probe, len);
  if (st != HAL_OK) return Failed(log, "probe GET_CUR", st);
  payload = rd32(probe + 22);
  log("CAM", "320x240: interval %lu, %lu bytes per frame, %lu per microframe",
      (unsigned long)rd32(probe + 4), (unsigned long)rd32(probe + 18), (unsigned long)payload);

  /* smallest single-packet alternate setting that is big enough */
  for (uint32_t i = 0U; i < cam->alt_count; i++)
  {
    const USB_Alt *a = &cam->alts[i];
    if (a->per_microframe == 1U && a->size >= payload && a->size <= 1024U
        && (alt == NULL || a->size < alt->size)) alt = a;
  }
  if (alt == NULL) return Failed(log, "no single-packet alternate setting is big enough", HAL_ERROR);

  st = USB_Control(hhcd, 0x21U, 0x01U, 0x0200U, cam->vs_interface, probe, len);
  if (st != HAL_OK) return Failed(log, "commit", st);
  st = USB_Control(hhcd, 0x01U, 0x0BU, alt->alt, cam->vs_interface, NULL, 0U);   /* SET_INTERFACE */
  if (st != HAL_OK) return Failed(log, "SET_INTERFACE", st);
  log("CAM", "Streaming: alt %u, %u bytes, EP 0x%02X", alt->alt, alt->size, cam->endpoint);

  packet_size = alt->size;
  st = HAL_HCD_HC_Init(hhcd, CH_VIDEO, cam->endpoint, USB_DEVICE_ADDRESS,
                       (uint8_t)HAL_HCD_GetCurrentSpeed(hhcd), EP_TYPE_ISOC, packet_size);
  if (st != HAL_OK) return Failed(log, "video channel", st);

  /* CPU cycle counter, used to time the packet handling */
  DCB->DEMCR |= DCB_DEMCR_TRCENA_Msk;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

  done = 0U; have_fid = 0U; collecting = 0U;
  filling = 0U; longest_cycles = 0U;
  events = errors = with_data = good = bad = last_bad = 0U;
  streaming = 1U;
  Submit(hhcd);

  start = seen_at = HAL_GetTick();
  seen = 0U;
  while (!done && HAL_GetTick() - start < TIMEOUT_MS)
  {
    if (events != seen)
    {
      seen = events;
      seen_at = HAL_GetTick();
    }
    else if (HAL_GetTick() - seen_at > STALL_MS)   /* the chain stopped: restart it */
    {
      restarts++;
      (void)HAL_HCD_HC_Halt(hhcd, CH_VIDEO);
      HAL_Delay(2);
      if (events == seen) Submit(hhcd);
      seen_at = HAL_GetTick();
    }
  }

  streaming = 0U;
  elapsed = HAL_GetTick() - start;
  (void)HAL_HCD_HC_Halt(hhcd, CH_VIDEO);
  HAL_Delay(2);
  (void)USB_Control(hhcd, 0x01U, 0x0BU, 0U, cam->vs_interface, NULL, 0U);        /* stop video */

  log("CAM", "Packets %lu (%lu with data), errors %lu, restarts %lu", (unsigned long)events,
      (unsigned long)with_data, (unsigned long)errors, (unsigned long)restarts);
  log("CAM", "Time %lu ms = %lu microframes, caches I=%u D=%u, slowest packet %lu us",
      (unsigned long)elapsed, (unsigned long)(elapsed * 8U),
      (SCB->CCR & SCB_CCR_IC_Msk) ? 1U : 0U, (SCB->CCR & SCB_CCR_DC_Msk) ? 1U : 0U,
      (unsigned long)(longest_cycles / (SystemCoreClock / 1000000U)));
  log("CAM", "Frames: %lu complete, %lu bad (last bad one had %lu of %lu bytes)",
      (unsigned long)good, (unsigned long)bad, (unsigned long)last_bad, (unsigned long)FRAME_BYTES);
  if (!done) return Failed(log, "no usable frame before the timeout", HAL_TIMEOUT);

  SendImage(uart, log);
  return HAL_OK;
}