/* AI-assisted independent bus oracle. Source letters as in bk7258_psram.c.
 * Seed values and fault signatures below are synthetic test data.
 */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include "bk7258_psram.h"
#include "replay.h"

#define BASE 0x60190000u /* B:43 G:12-15 */
#define SIZE (2u * 1024u * 1024u)
static uint32_t ram[SIZE / 4];

enum fault
{
  OK, NO_PLL, OWNED, BUSY_SPI, SPI_AFTER_WRITE, BAD_ID, READ_STUCK,
  WRITE_STUCK, MR4_STUCK, GATE_FAIL, RETRY, WRONG_MODE_TIMEOUT,
  BIT_FLIP, WRAP, EDGE, CACHED
};

static struct
{
  enum fault fault;
  unsigned int irq, writes, waits, resets, busy, spi, polls, transfers;
  unsigned int reads, stores, count;
  uint32_t ana, power, clk, gate, global, mode, timing;
  uint32_t cmd, addr, data, result, mr[9];
  bool large, stuck;
  char trace[128];
} m;

static void record(char event)
{
  assert(m.count + 1 < sizeof(m.trace));
  m.trace[m.count++] = event;
}

static void reset(enum fault fault, bool large)
{
  memset(&m, 0, sizeof(m));
  m.fault = fault;
  m.large = large;
  m.ana = 0x61234567;
  m.power = large ? 0x60000480 : 0x600004a0;
  m.clk = 0x050387ef;
  m.gate = 0x10100004;
  m.global = 0x80;
  m.mode = 0x55;
  m.timing = 0x66;
}

irqstate_t enter_critical_section(void)
{
  return m.irq++;
}

void leave_critical_section(irqstate_t flags)
{
  assert(m.irq == flags + 1);
  m.irq = flags;
}

void fence(void)
{
  assert(!m.irq);
}

void up_udelay(unsigned int us)
{
  assert(!m.irq && us == 1000 && m.ana == 0x91234567); /* H:425 D:323 */
  assert(++m.waits <= 2);
  assert(!bk7258_psram_is_ready());
  assert(bk7258_psram_init() == -EBUSY);
  record('D');
}

static size_t index_of(uintptr_t a)
{
  assert(a >= BASE && a < BASE + SIZE && !(a & 3));
  assert(m.irq == 0 && m.waits == 2);
  return (a - BASE) % (m.fault == WRAP ? SIZE / 2 : SIZE) / 4;
}

/* H:33-77,209-265,310-359. A transaction completes after one busy
 * sample, unless fault injection holds the corresponding command bit.
 */
static void command(uint32_t v)
{
  assert(m.waits == 1 && m.global == 0x83 && m.timing == 0x380);
  assert((m.clk & 0x30) == 0x10 && (m.gate & 0x80000));
  assert(m.mode == 0xd8054041 || m.mode == 0xd8054049);
  bool right = (m.mode == 0xd8054049) == m.large;
  if (v == 4)
    {
      m.resets++;
      m.mr[0] = right ? (m.large ? 0x8d08 : 0x8d09) : 0;
      if (m.fault == BAD_ID)
        {
          m.mr[0] = 0x1c8f;
        }

      m.mr[4] = 0xab3a;
      m.mr[8] = 0x9101;
      record('X');
      return;
    }

  assert(!m.cmd && (v == 1 || v == 2));
  assert(m.addr == 0 || m.addr == 4 || (m.large && m.addr == 8));
  m.cmd = v;
  m.busy = 1;
  m.transfers++;
  m.stuck = (v == 2 && (m.fault == READ_STUCK ||
             (m.fault == MR4_STUCK && m.addr == 4) ||
             (m.fault == RETRY && m.transfers == 1) ||
             (m.fault == WRONG_MODE_TIMEOUT && !right))) ||
            (v == 1 && m.fault == WRITE_STUCK);
  if (v == 1)
    {
      assert(right && m.fault != BAD_ID);
      assert(m.data == (m.addr == 0 ? (m.large ? 0x8d1a : 0x8d13) :
                        m.addr == 4 ? 0xabda : 0x9141));
    }

  record(v == 1 ? 'w' : 'r');
  record((char)('0' + m.addr));
}

uint32_t rd(uintptr_t a)
{
  if (a == 0xe000ed14u) /* A:517,675-676,2333,2347 */
    {
      return m.fault == CACHED ? 0x10000u : 0;
    }

  if (a >= BASE)
    {
      uint32_t v = ram[index_of(a)];
      m.reads++;
      if ((m.fault == BIT_FLIP && a == BASE + 36) ||
          (m.fault == EDGE && m.reads == SIZE / 4 + 1))
        {
          return v ^ 0x100;
        }

      return v;
    }

  assert(++m.polls < 1000);
  switch (a)
    {
      case 0x44010114: return m.fault == NO_PLL ? 0 : 0x20; /* S:2307,2324 */
      case 0x440100e8: /* L:36-58 */
        if (m.fault == BUSY_SPI || (m.fault == SPI_AFTER_WRITE && m.writes))
          {
            return 0x2000;
          }

        if (m.spi)
          {
            m.spi--;
            return 0x2000;
          }

        return 0;
      case 0x44010134: return m.ana;    /* S:2674 */
      case 0x44010040: return m.power;  /* S:673 */
      case 0x44010024: return m.clk;    /* S:242 */
      case 0x44010030: return m.gate | (m.fault == OWNED ? 0x80000 : 0); /* S:344,403 */
      case 0x46080008: return m.global; /* P:44 */
      case 0x46080010: return m.mode;   /* P:84 */
      case 0x46080014: return m.timing; /* P:106 */
      case 0x46080020:                  /* P:119 */
        if (m.cmd && (m.stuck || m.busy))
          {
            m.busy = 0;
            return m.cmd;
          }

        if (m.cmd == 1)
          {
            m.mr[m.addr] = m.data;
          }
        else if (m.cmd == 2)
          {
            m.result = m.mr[m.addr];
          }

        m.cmd = 0;
        return 0;
      case 0x4608002c:                  /* P:158 */
        assert(!m.cmd);
        return m.result;
      default: assert(0 && "unexpected read"); return 0;
    }
}

void wr(uintptr_t a, uint32_t v)
{
  if (a >= BASE)
    {
      ram[index_of(a)] = v;
      m.stores++;
      return;
    }

  m.writes++;
  if (a >= 0x46080000) /* B:76 */
    {
      assert((m.gate & 0x80000) && !(m.power & 0x20));
    }

  switch (a)
    {
      case 0x44010134: /* S:2674,2706-2713 */
        assert(m.irq && !m.spi && !((m.ana ^ v) & 0x0fffffff));
        if (m.writes <= 3)
          {
            assert(v == (m.writes == 1 ? 0x71234567u :
                         m.writes == 2 ? 0x11234567u : 0x91234567u));
          }

        m.spi = 1;
        m.ana = v;
        record('A');
        break;
      case 0x44010040: /* S:673,690,762 */
        assert(m.irq && !((m.power ^ v) & ~0x20u) && (v & 0x20000000));
        m.power = v;
        record('P');
        break;
      case 0x44010024: /* S:242,250-254 */
        assert(m.irq && !((m.clk ^ v) & ~0x30u));
        m.clk = v;
        record('C');
        break;
      case 0x44010030: /* S:344,403 */
        assert(m.irq && !((m.gate ^ v) & ~0x80000u));
        if (m.fault != GATE_FAIL)
          {
            m.gate = v;
          }

        record('G');
        break;
      case 0x46080008: /* P:44-72 H:368-373 */
        assert(m.irq && !((m.global ^ v) & ~3u));
        if (!(v & 1))
          {
            m.cmd = 0;
          }

        m.global = v;
        record('R');
        break;
      case 0x46080010: m.mode = v; record('M'); break;     /* P:84 */
      case 0x46080014: m.timing = v; record('T'); break;   /* P:106 */
      case 0x46080020: command(v); break;                   /* P:119 */
      case 0x46080024: m.addr = v; break;                   /* P:132 */
      case 0x46080028: m.data = v; break;                   /* P:145 */
      default: assert(0 && "unexpected write");
    }
}

static void failure(enum fault fault, int expected, bool large)
{
  reset(fault, large);
  assert(bk7258_psram_init() == -expected);
  assert(!bk7258_psram_is_ready() && !m.irq);
  assert(m.clk == 0x050387ef && m.gate == 0x10100004);
  assert(m.power == (large ? 0x60000480u : 0x600004a0u));
  assert(m.global == 0x80 && m.mode == 0x55 && m.timing == 0x66);
  if (fault == SPI_AFTER_WRITE)
    {
      assert(m.writes == 1); /* never overwrite a pending analog transfer */
    }
  else
    {
      assert(m.ana == 0x61234567);
    }
}

int main(int argc, char **argv)
{
  assert(argc == 2);
  bool large = strcmp(argv[1], "128") == 0 || strcmp(argv[1], "silent") == 0;
  assert(bk7258_psram_selftest(BASE, SIZE) == -ENODEV);
  failure(NO_PLL, EAGAIN, large);
  failure(OWNED, EBUSY, large);
  failure(BUSY_SPI, ETIMEDOUT, large);
  failure(SPI_AFTER_WRITE, ETIMEDOUT, large);
  failure(GATE_FAIL, EIO, large);
  failure(BAD_ID, ENODEV, large);
  assert(m.transfers == 2);
  failure(READ_STUCK, ETIMEDOUT, large);
  assert(m.resets == 10);
  failure(WRITE_STUCK, ETIMEDOUT, large);
  failure(MR4_STUCK, ETIMEDOUT, large);
  assert(m.resets == (large ? 6u : 5u));
  printf("PASS APS%s preconditions, ID rejection, timeout and rollback\n", large ? "128" : "64");

  reset(strcmp(argv[1], "retry") == 0 ? RETRY :
        strcmp(argv[1], "silent") == 0 ? WRONG_MODE_TIMEOUT : OK, large);
  assert(bk7258_psram_init() == 0 && bk7258_psram_is_ready());
  assert(m.irq == 0 && m.waits == 2 && m.clk == 0x050387ff);
  assert(m.mr[4] == 0xabda && m.gate == 0x10180004);
  if (m.fault == WRONG_MODE_TIMEOUT)
    {
      assert(m.resets == 6);
      puts("PASS silent MODE6, MODE7 fallback");
      return 0;
    }

  if (m.fault == RETRY)
    {
      assert(m.resets == 2);
      puts("PASS transient read timeout recovery");
      return 0;
    }

  assert(strcmp(m.trace, large ? "AAADCCGRRMTXr0MTXr0w0r4w4r8w8DCC" :
                                 "AAADPCCGRRMTXr0w0r0r4w4DCC") == 0);
  unsigned int before = m.polls;
  assert(bk7258_psram_init() == 0 && m.polls == before);
  printf("PASS APS%s order, shared fields, reentry, idempotence\n", argv[1]);

  assert(bk7258_psram_selftest(BASE, 0) == -EINVAL);
  assert(bk7258_psram_selftest(BASE + 4, SIZE) == -EINVAL);
  assert(bk7258_psram_selftest(BASE, SIZE - 4) == -EINVAL);
  assert(bk7258_psram_selftest(BASE - 32, 32) == -EINVAL);
  assert(bk7258_psram_selftest(0x606fffe0u, 64) == -EINVAL);
  assert(bk7258_psram_selftest(BASE, SIZE_MAX - 31) == -EINVAL);
  m.fault = CACHED;
  assert(bk7258_psram_selftest(BASE, SIZE) == -EBUSY && !m.stores);
  m.fault = OK;
  assert(bk7258_psram_selftest(BASE, SIZE) == 0);
  assert(m.stores == 2 * SIZE / 4 && m.reads == m.stores + 4 * SIZE / 32);
  m.fault = BIT_FLIP;
  assert(bk7258_psram_selftest(BASE, SIZE) == -EIO);
  m.fault = WRAP;
  assert(bk7258_psram_selftest(BASE, SIZE) == -EIO);
  m.fault = EDGE;
  m.reads = 0;
  assert(bk7258_psram_selftest(BASE, SIZE) == -EIO);
  puts("PASS 2 MiB, D-cache guard, bounds, bit flip, 1 MiB wrap, boundary reread");
  return 0;
}
