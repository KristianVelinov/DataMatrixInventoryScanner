#include "usbc_power.h"
#include "tcpp03.h"

#define DEBOUNCE_READS   3U     /* 3 x 100 ms of the same state */
#define OCP_FLAG         0x02U  /* TCPP03 flag: VBUS over-current */
#define MAX_RETRIES      3U
#define RETRY_DELAY_MS   500U
#define STABLE_AFTER_MS  5000U  /* this long without a fault resets the retry count */

typedef enum { PORT_UNATTACHED, PORT_POWERED, PORT_FAULTED } PortState;

static PortState port = PORT_UNATTACHED;
static uint32_t retries = 0;
static uint32_t since = 0;      /* tick of the last power-on or fault */
static uint8_t fault_flags = 0;

/* A device is attached when exactly one CC line shows Rd */
static int IsAttached(CC_State cc1, CC_State cc2)
{
  return (cc1 == CC_RD) != (cc2 == CC_RD);
}

static void PowerOff(I2C_HandleTypeDef *hi2c)
{
  (void)TCPP03_SetSource(hi2c, TCPP03_SOURCE_DISCHARGE);
  HAL_Delay(50);
  (void)TCPP03_SetSource(hi2c, TCPP03_SOURCE_IDLE);
}

static USBC_Event Fault(I2C_HandleTypeDef *hi2c, USBC_Status *s)
{
  fault_flags = s->flags;   /* keep the reason before switching off */
  PowerOff(hi2c);
  port = PORT_FAULTED;
  since = HAL_GetTick();
  s->retries = retries;
  return USBC_EVENT_FAULT;
}

static int PowerOn(I2C_HandleTypeDef *hi2c, USBC_Status *s)
{
  s->i2c = TCPP03_SetSource(hi2c, TCPP03_SOURCE_READY);
  if (s->i2c != HAL_OK) return 0;
  HAL_Delay(5);

  s->i2c = TCPP03_ReadFlags(hi2c, &s->flags);
  /* refuse on a fault, or if something else is already driving VBUS */
  if (s->i2c != HAL_OK || (s->flags & (TCPP03_FLAG_FAULTS | TCPP03_FLAG_VBUS_OK))) return 0;

  s->i2c = TCPP03_SetSource(hi2c, TCPP03_SOURCE_ON);
  if (s->i2c != HAL_OK) return 0;
  HAL_Delay(50);

  s->i2c = TCPP03_ReadFlags(hi2c, &s->flags);
  return s->i2c == HAL_OK
         && (s->flags & TCPP03_FLAG_FAULTS) == 0U
         && (s->flags & TCPP03_FLAG_VBUS_OK) != 0U;
}

USBC_Event USBC_Power_Task(I2C_HandleTypeDef *hi2c, USBC_Status *s)
{
  static int last = 0;
  static uint32_t count = 0;
  int attached;

  USBC_CC_Read(&s->cc1, &s->cc2);
  attached = IsAttached(s->cc1, s->cc2);
  if (attached != last) { last = attached; count = 0; }
  if (count < DEBOUNCE_READS) count++;

  /* watch for faults on every call while powered */
  if (port == PORT_POWERED)
  {
    s->i2c = TCPP03_ReadFlags(hi2c, &s->flags);
    if (s->i2c != HAL_OK || (s->flags & TCPP03_FLAG_FAULTS))
    {
      return Fault(hi2c, s);
    }
    if (HAL_GetTick() - since > STABLE_AFTER_MS) retries = 0;
  }

  if (count < DEBOUNCE_READS) return USBC_EVENT_NONE;

  /* over-current only: try again a few times, then stay off until unplugged */
  if (port == PORT_FAULTED && attached && (fault_flags & OCP_FLAG)
      && retries < MAX_RETRIES && HAL_GetTick() - since > RETRY_DELAY_MS)
  {
    retries++;
    port = PORT_UNATTACHED;
  }

  if (port == PORT_UNATTACHED && attached)
  {
    if (PowerOn(hi2c, s))
    {
      port = PORT_POWERED;
      since = HAL_GetTick();
      s->retries = retries;
      return USBC_EVENT_VBUS_ON;
    }
    return Fault(hi2c, s);
  }

  if (port != PORT_UNATTACHED && !attached)
  {
    PortState previous = port;
    PowerOff(hi2c);
    port = PORT_UNATTACHED;
    retries = 0;
    return (previous == PORT_POWERED) ? USBC_EVENT_VBUS_OFF : USBC_EVENT_NONE;
  }

  return USBC_EVENT_NONE;
}