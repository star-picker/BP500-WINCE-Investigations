/*
 * nand_payload.c - read-only GPMI + APBH-DMA NAND reader payload
 * for i.MX233 / STMP3780 (chip id 0x3780) running under Rockbox hwemul 2.8.2.
 *
 * Freestanding ARM926EJ-S code, linked at 0x3A00, entered by hwemul CALL.
 * Implements the fixed ABI in docs/payload-abi.md.  See docs/apbh-dma-spec.md
 * for every register/bit value and its source citation.
 *
 * Hard rules honoured here:
 *  - no libc / no libgcc calls (memset/memcpy defined locally, no 64-bit
 *    divide, no division/modulo at all),
 *  - all waits are iteration-capped; the payload always returns,
 *  - never issues NAND program/erase opcodes (0x80/0x10/0x60/0xD0),
 *  - code at 0x3A00..0x6000, data buffer 0x6000..0x683F, result 0x7C00..0x7CFF,
 *    control 0x7F00..0x7F1F.  The stack is the hwemul stack 0x2940..0x3940.
 *    NOTE: 0x3940..0x8000 is hwemul's USB transfer buffer; the whole image is
 *    uploaded in ONE control transfer and CALLed at 0x3A00 before any other
 *    transfer.  0x3940 itself must never be a code entry (it wedges the SoC).
 *
 * Register layout sources:
 *  - i.MX23 bases: barebox-src/include/mach/mxs/imx23-regs.h:8-10
 *    and uboot2020/arch/arm/include/asm/arch-mxs/regs-base.h:20-40
 *  - GPMI register map: uboot2020/arch/arm/include/asm/mach-imx/regs-gpmi.h:18-35
 *    (each mxs_reg_32 is 4 words: reg/set/clr/tog, see
 *     barebox-src/include/mach/mxs/regs-common.h:43-47)
 *  - APBH register map (MX23): uboot2020/arch/arm/include/asm/mach-imx/regs-apbh.h:19-96
 *    channel block = 0x40 + n*0x70, next at +0x10, sema at +0x40
 *  - BCH register map: uboot2020/arch/arm/include/asm/mach-imx/regs-bch.h:18-43
 *  - DMA descriptor/command bits: barebox-src/include/dma/apbh-dma.h:86-112
 *  - GPMI command/ECC words: barebox-src/include/soc/imx/gpmi-nand.h:6-103
 *  - MX23 APBH channel numbering: uboot2020/arch/arm/include/asm/mach-imx/dma.h:24-35
 *    (GPMI0 = channel 4 on MX23)
 */

typedef unsigned char u8;
typedef unsigned int u32;

/* ---- fixed memory map (docs/payload-abi.md) ---------------------------- */
#define DATA_BUF   0x00006000u
#define RESULT     0x00007C00u
#define CONTROL    0x00007F00u

#define CTL_MAGIC  (*(volatile u32 *)(CONTROL + 0x00))
#define CTL_OP     (*(volatile u32 *)(CONTROL + 0x04))
#define CTL_ROW    (*(volatile u32 *)(CONTROL + 0x08))
#define CTL_COLUMN (*(volatile u32 *)(CONTROL + 0x0C))
#define CTL_LENGTH (*(volatile u32 *)(CONTROL + 0x10))
#define CTL_FLAGS  (*(volatile u32 *)(CONTROL + 0x14))

#define RES_MAGIC  (*(volatile u32 *)(RESULT + 0x00))
#define RES_STAGE  (*(volatile u32 *)(RESULT + 0x04))
#define RES_STATUS (*(volatile u32 *)(RESULT + 0x08))
#define RES_EXTRA  (*(volatile u32 *)(RESULT + 0x0C))
#define RES_REGS   ((volatile u32 *)(RESULT + 0x10))
#define RES_DEBUG  ((volatile u8 *)(RESULT + 0x60))
#define RES_DESC   ((volatile u32 *)(RESULT + 0xA0))

#define PLDY_MAGIC 0x504C4459u /* "PLDY" */
#define RES1_MAGIC 0x52455331u /* "RES1" */

/* ---- register bases (i.MX23) ------------------------------------------ */
#define GPMI_BASE     0x8000C000u
#define BCH_BASE      0x8000A000u
#define APBH_BASE     0x80004000u
#define CLKCTRL_BASE  0x80040000u
#define PINCTRL_BASE  0x80018000u

/* GPMI (offsets from regs-gpmi.h; 4-word alias blocks) */
#define GPMI_CTRL0        (GPMI_BASE + 0x000u)
#define GPMI_CTRL0_SET    (GPMI_BASE + 0x004u)
#define GPMI_CTRL0_CLR    (GPMI_BASE + 0x008u)
#define GPMI_COMPARE      (GPMI_BASE + 0x010u)
#define GPMI_ECCCTRL      (GPMI_BASE + 0x020u)
#define GPMI_ECCCOUNT     (GPMI_BASE + 0x030u)
#define GPMI_CTRL1        (GPMI_BASE + 0x060u)
#define GPMI_CTRL1_SET    (GPMI_BASE + 0x064u)
#define GPMI_CTRL1_CLR    (GPMI_BASE + 0x068u)
#define GPMI_TIMING0      (GPMI_BASE + 0x070u)
#define GPMI_TIMING1      (GPMI_BASE + 0x080u)
#define GPMI_DATA         (GPMI_BASE + 0x0A0u)
#define GPMI_STAT         (GPMI_BASE + 0x0B0u)
#define GPMI_STAT_CLR     (GPMI_BASE + 0x0B8u)
#define GPMI_DEBUG        (GPMI_BASE + 0x0C0u)
#define GPMI_VERSION      (GPMI_BASE + 0x0D0u)

/* BCH (offsets from regs-bch.h) */
#define BCH_CTRL          (BCH_BASE + 0x000u)
#define BCH_CTRL_SET      (BCH_BASE + 0x004u)
#define BCH_CTRL_CLR      (BCH_BASE + 0x008u)
#define BCH_STATUS0       (BCH_BASE + 0x010u)
#define BCH_LAYOUTSELECT  (BCH_BASE + 0x070u)
#define BCH_FLASH0LAYOUT0 (BCH_BASE + 0x080u)
#define BCH_FLASH0LAYOUT1 (BCH_BASE + 0x090u)
#define BCH_VERSION       (BCH_BASE + 0x0F0u)

/* APBH (MX23: ctrl0/1/2 then 8 channel blocks of 0x70 starting at 0x40) */
#define APBH_CTRL0        (APBH_BASE + 0x000u)
#define APBH_CTRL0_SET    (APBH_BASE + 0x004u)
#define APBH_CTRL0_CLR    (APBH_BASE + 0x008u)
#define APBH_CTRL1        (APBH_BASE + 0x010u)
#define APBH_CTRL1_SET    (APBH_BASE + 0x014u)
#define APBH_CTRL1_CLR    (APBH_BASE + 0x018u)
#define APBH_CTRL2        (APBH_BASE + 0x020u)
#define APBH_CTRL2_CLR    (APBH_BASE + 0x028u)
#define APBH_CH_BASE(n)   (APBH_BASE + 0x040u + (n) * 0x70u)
#define APBH_CH_CUR(n)    (APBH_CH_BASE(n) + 0x00u)
#define APBH_CH_NXT(n)    (APBH_CH_BASE(n) + 0x10u)
#define APBH_CH_CMD(n)    (APBH_CH_BASE(n) + 0x20u)
#define APBH_CH_BAR(n)    (APBH_CH_BASE(n) + 0x30u)
#define APBH_CH_SEMA(n)   (APBH_CH_BASE(n) + 0x40u)
#define APBH_CH_DBG1(n)   (APBH_CH_BASE(n) + 0x50u)
#define APBH_CH_DBG2(n)   (APBH_CH_BASE(n) + 0x60u)
#define APBH_VERSION      (APBH_BASE + 0x3C0u)

#define CLKCTRL_GPMI      (CLKCTRL_BASE + 0x080u)
#define CLKCTRL_XBUS      (CLKCTRL_BASE + 0x040u)
#define CLKCTRL_HBUS      (CLKCTRL_BASE + 0x030u)
#define CLKCTRL_CLKSEQ    (CLKCTRL_BASE + 0x110u)

#define PINCTRL_MUXSEL(n) (PINCTRL_BASE + 0x100u + (n) * 0x10u)

#define CLKGATE_BIT 0x80000000u /* CLKCTRL_*_CLKGATE, regs-clkctrl-mx23.h:131 */

/* ---- GPMI bits (barebox gpmi-nand.h) ---------------------------------- */
#define CTRL0_SFTRST       0x80000000u
#define CTRL0_CLKGATE      0x40000000u
#define CTRL0_RUN          0x20000000u /* status in DMA mode, never set here */
#define CTRL0_UDMA         0x04000000u
#define CTRL0_CMD_WRITE    0x00000000u
#define CTRL0_CMD_READ     0x01000000u
#define CTRL0_CMD_RDCMP    0x02000000u
#define CTRL0_WAIT_READY   0x03000000u
#define CTRL0_WORD_LENGTH  0x00800000u /* 8-bit NAND bus */
#define CTRL0_CS(cs)       ((u32)(cs) << 20)
#define CTRL0_ADDR_DATA    0x00000000u
#define CTRL0_ADDR_CLE     0x00020000u
#define CTRL0_ADDR_ALE     0x00040000u
#define CTRL0_ADDR_INC     0x00010000u
#define CTRL0_LOCK_CS      0x00400000u /* RM: bit22 (i.MX23) */
#define CTRL0_COUNT(n)     ((u32)(n) & 0xFFFFu)

#define CTRL1_GPMI_MODE       0x00000001u /* 0 = NAND mode */
#define CTRL1_ATA_IRQRDY_POL  0x00000004u
#define CTRL1_DEV_RESET       0x00000008u
#define CTRL1_BURST_EN        0x00000100u
#define CTRL1_BCH_MODE        0x00040000u
#define CTRL1_GANGED_RDYBUSY  0x00080000u
#define CTRL1_DECOUPLE_CS     0x01000000u

#define DEBUG_READY0_OFFSET 28u /* GPI_DEBUG[28+cs] = R/B# for MX23 */

/* ---- APBH bits -------------------------------------------------------- */
#define APBH_CTRL0_SFTRST   0x80000000u
#define APBH_CTRL0_CLKGATE  0x40000000u
#define APBH_CTRL0_BURST8   0x20000000u
#define APBH_CTRL0_APB_BURST 0x10000000u
#define APBH_CH_GATE_BIT(ch)  (1u << ((ch) + 8))
#define APBH_CH_RESET_BIT(ch) (1u << ((ch) + 16))
#define APBH_CTRL1_STAT_BIT(ch)  (1u << (ch))
#define APBH_CTRL1_IRQEN_BIT(ch) (1u << ((ch) + 16))
/* APBH_CTRL2: CHn_ERROR_STATUS = bit (n+16), CHn_ERROR_IRQ = bit n
 * (uboot2020 regs-apbh.h:325-356) */
#define APBH_CH_ERR_STAT_BIT(ch) (1u << ((ch) + 16))
#define APBH_CH_ERR_IRQ_BIT(ch)  (1u << (ch))

/* descriptor command word bits (apbh-dma.h:86-101) */
#define DMA_CMD_WRITE   0x1u
#define DMA_CMD_READ    0x2u
#define DMA_CHAIN       0x00000004u
#define DMA_IRQ         0x00000008u
#define DMA_NAND_LOCK   0x00000010u
#define DMA_WAIT_READY  0x00000020u
#define DMA_DEC_SEM     0x00000040u
#define DMA_WAIT4END    0x00000080u
#define DMA_PIO_WORDS(n) ((u32)(n) << 12)
#define DMA_XFER(n)      ((u32)(n) << 16)

/* descriptors are 32-byte aligned and 32-byte strided (MXS_DMA_ALIGNMENT) */
typedef struct {
    u32 next;      /* word 0: address of next command block               */
    u32 cmd;       /* word 1: CHn_CMD (command/flags/pio count/xfer count) */
    u32 bar;       /* word 2: buffer address                             */
    u32 pio[15];   /* words 3..: PIO words written to the peripheral      */
    u32 pad[6];    /* pad to 96 bytes so sizeof is a multiple of 32       */
} dma_desc_t __attribute__((aligned(32)));

static dma_desc_t g_desc[4] __attribute__((section(".dma")));
static u8 g_cmd[32]         __attribute__((section(".dma")));  /* DMA src */
static u32 g_inited;                                            /* skip re-init after first call */
static u8 g_tmp[16]         __attribute__((section(".dma")));  /* DMA dst */

/* ---- tiny freestanding helpers ---------------------------------------- */
#define NOINLINE __attribute__((noinline))

void *memset(void *dst, int c, unsigned int n)
{
    u8 *d = (u8 *)dst;
    while (n--) *d++ = (u8)c;
    return dst;
}
void *memcpy(void *dst, const void *src, unsigned int n)
{
    u8 *d = (u8 *)dst; const u8 *s = (const u8 *)src;
    while (n--) *d++ = *s++;
    return dst;
}

static u32 rd(u32 a)            { return *(volatile u32 *)a; }
static void wr(u32 a, u32 v)    { *(volatile u32 *)a = v; }
static u8 rdb(u32 a)            { return *(volatile u8 *)a; }

static void stage(u32 s) { RES_STAGE = s; }

static NOINLINE void delay_loop(volatile u32 n)
{
    while (n--) __asm__ volatile("" ::: "memory");
}

/* ---- debug string builder (64-byte ASCIIZ at RESULT+0x60) -------------- */
static u32 g_dbg_len;

static NOINLINE void dbg_reset(void) { g_dbg_len = 0; RES_DEBUG[0] = 0; }
static NOINLINE void dbg_ch(char c)
{
    if (g_dbg_len < 63) {
        RES_DEBUG[g_dbg_len++] = (u8)c;
        RES_DEBUG[g_dbg_len] = 0;
    }
}
static NOINLINE void dbg_str(const char *s) { while (*s) dbg_ch(*s++); }
static NOINLINE void dbg_hex(u32 v)
{
    int i;
    for (i = 7; i >= 0; i--) {
        u32 d = (v >> (u32)(i * 4)) & 0xFu;
        dbg_ch((char)(d < 10 ? ('0' + d) : ('A' + d - 10)));
    }
}
static NOINLINE void res_set(u32 status, const char *why)
{
    RES_STATUS = status;
    dbg_reset();
    dbg_str(why);
}

/* ---- NAND pin mux ------------------------------------------------------ */
/*
 * i.MX23 PINCTRL: base 0x80018000, MUXSEL at 0x100, 2 bits/pin, register
 * 0x100 + bank*0x20 + (pin/16)*0x10, shift (pin%16)*2
 * (uboot2020/drivers/pinctrl/nxp/pinctrl-mxs.c:45-59,164-168 and
 *  uboot/arch/arm/cpu/arm926ejs/mxs/iomux.c:34-42).
 * Pad -> bank/pin mapping from barebox iomux-imx23.h with PORTF() of
 * barebox include/mach/mxs/iomux.h:87.
 */
static void pad_mux_func0(u32 bank, u32 pin)
{
    u32 a = 0x100u + bank * 0x20u + (pin / 16u) * 0x10u;
    u32 sh = (pin % 16u) * 2u;
    u32 v = rd(PINCTRL_BASE + a);
    v &= ~(0x3u << sh);
    wr(PINCTRL_BASE + a, v);
}

static void pinctrl_nand(void)
{
    u32 i;
    /* barebox iomux.h:87 PORTF(bank,bit) for i.MX23 encodes
     *   real_bank = bank/2, real_pin = ((bank&1)<<4)|bit.
     * So PORTF(1,0)=bank0/16, PORTF(5,12)=bank2/28. Our earlier code
     * wrote the raw PORTF values and left CLE/ALE/RDY/WRN/RDN/CE as GPIO. */
    for (i = 0; i < 8; i++) pad_mux_func0(0, i); /* GPMI_D0..D7  PORTF(0,0..7) */
    pad_mux_func0(0, 16);  /* GPMI_CLE   PORTF(1,0)  */
    pad_mux_func0(0, 17);  /* GPMI_ALE   PORTF(1,1)  */
    pad_mux_func0(0, 19);  /* GPMI_RDY0  PORTF(1,3)  */
    pad_mux_func0(0, 20);  /* GPMI_RDY1  PORTF(1,4)  */
    pad_mux_func0(0, 23);  /* GPMI_WPM   PORTF(1,7)  */
    pad_mux_func0(0, 24);  /* GPMI_WRN   PORTF(1,8)  */
    pad_mux_func0(0, 25);  /* GPMI_RDN   PORTF(1,9)  */
    pad_mux_func0(2, 27);  /* GPMI_CE1N  PORTF(5,11) */
    pad_mux_func0(2, 28);  /* GPMI_CE0N  PORTF(5,12) */
}

/* ---- block reset helpers ---------------------------------------------- */
/* Standard MXS soft-reset sequence, cf. uboot2020/arch/arm/mach-imx/misc.c:44-75 */
#define CAP_INIT 20000u

static int reset_block(u32 base)
{
    volatile u32 i;

    /* Exact u-boot arch/arm/mach-imx/misc.c mxs_reset_block() sequence.
     * The SFTRST pulse is REQUIRED: merely clearing the bits leaves the
     * block's internal state (including stuck commands) untouched.  Asserting
     * SFTRST makes the hardware gate CLKGATE automatically, hence the
     * 'wait for CLKGATE set' step. */
    wr(base + 0x08u, 0x80000000u);            /* clear SFTRST */
    for (i = 0; i < CAP_INIT; i++) if (!(rd(base) & 0x80000000u)) break;
    if (i == CAP_INIT) return -1;

    wr(base + 0x08u, 0x40000000u);            /* clear CLKGATE */

    wr(base + 0x04u, 0x80000000u);            /* pulse: set SFTRST */
    for (i = 0; i < CAP_INIT; i++) if (rd(base) & 0x40000000u) break;
    if (i == CAP_INIT) return -2;

    wr(base + 0x08u, 0x80000000u);            /* clear SFTRST */
    for (i = 0; i < CAP_INIT; i++) if (!(rd(base) & 0x80000000u)) break;
    if (i == CAP_INIT) return -3;

    wr(base + 0x08u, 0x40000000u);            /* clear CLKGATE */
    for (i = 0; i < CAP_INIT; i++) if (!(rd(base) & 0x40000000u)) break;
    if (i == CAP_INIT) return -4;
    return 0;
}

/* ---- APBH DMA channel 4 (GPMI0 on MX23) ------------------------------- */
#define APBH_CH 4u

/* chip select used by nand_send()/nand_read(); op5 tries CS0..CS3 */
static u32 g_cs;
static u32 g_cs_flags;
static u32 g_last_c1, g_last_c2, g_last_dbg1, g_last_sema, g_last_i, g_last_r;

static int apbh_init(void)
{
    volatile u32 i;

    /* block reset (APBH_CTRL0: bit31 SFTRST, bit30 CLKGATE) */
    if (reset_block(APBH_BASE + 0x00u)) return -1;

    /* bursts off: APBH_DMA_BURST8/APB_BURST (u-boot apbh_dma.c:579-593) */
    wr(APBH_CTRL0_CLR, APBH_CTRL0_BURST8 | APBH_CTRL0_APB_BURST);

    /* ungate and reset channel 4; CTRL0 bit (ch+8)=gate, (ch+16)=reset */
    wr(APBH_CTRL0_CLR, APBH_CH_GATE_BIT(APBH_CH));
    wr(APBH_CTRL0_SET, APBH_CH_RESET_BIT(APBH_CH));
    wr(APBH_CTRL1_CLR, APBH_CTRL1_STAT_BIT(APBH_CH));
    wr(APBH_CTRL2_CLR, APBH_CTRL1_STAT_BIT(APBH_CH));
    wr(APBH_CH_SEMA(APBH_CH), 0);
    wr(APBH_CH_NXT(APBH_CH), 0);
    for (i = 0; i < CAP_INIT; i++) if (!(rd(APBH_CTRL0) & APBH_CH_GATE_BIT(APBH_CH))) break;
    if (i == CAP_INIT) return -2;
    return 0;
}

#define CAP_DMA 400000u

static int dma_run(dma_desc_t *d, u32 n)
{
    volatile u32 i;
    u32 r = 0xFFFFFFFFu;

    if (n == 0 || n > 6) return -1;
    if (n > 1) {
        d[0].next = (u32)&d[1];
        d[0].cmd |= DMA_CHAIN;
    }
    d[n - 1].next = (u32)&d[n - 1];

    wr(APBH_CTRL1_CLR, APBH_CTRL1_STAT_BIT(APBH_CH));
    wr(APBH_CTRL2_CLR, APBH_CH_ERR_IRQ_BIT(APBH_CH) | APBH_CH_ERR_STAT_BIT(APBH_CH));
    wr(APBH_CTRL0_CLR, APBH_CH_RESET_BIT(APBH_CH));
    wr(APBH_CTRL0_CLR, APBH_CH_GATE_BIT(APBH_CH));
    wr(APBH_CTRL1_SET, APBH_CTRL1_IRQEN_BIT(APBH_CH));

    wr(APBH_CH_NXT(APBH_CH), (u32)d);
    wr(APBH_CH_SEMA(APBH_CH), 1);

    for (i = 0; i < CAP_DMA; i++) {
        if (rd(APBH_CTRL1) & APBH_CTRL1_STAT_BIT(APBH_CH)) { r = 0; break; }
        if (rd(APBH_CTRL2) & (APBH_CH_ERR_IRQ_BIT(APBH_CH) |
                              APBH_CH_ERR_STAT_BIT(APBH_CH))) { r = 1; break; }
    }

    g_last_c1 = rd(APBH_CTRL1); g_last_c2 = rd(APBH_CTRL2);
    g_last_dbg1 = rd(APBH_CH_DBG1(APBH_CH)); g_last_sema = rd(APBH_CH_SEMA(APBH_CH));
    g_last_i = i; g_last_r = r;

    /* shut channel down again (u-boot apbh_dma.c:538-542) */
    wr(APBH_CTRL1_CLR, APBH_CTRL1_STAT_BIT(APBH_CH));
    wr(APBH_CTRL2_CLR, APBH_CH_ERR_IRQ_BIT(APBH_CH) | APBH_CH_ERR_STAT_BIT(APBH_CH));
    wr(APBH_CTRL0_SET, APBH_CH_RESET_BIT(APBH_CH));
    wr(APBH_CTRL1_CLR, APBH_CTRL1_IRQEN_BIT(APBH_CH));

    if (r == 0xFFFFFFFFu) return -2; /* timeout */
    if (r == 1) return -3;           /* APBH channel error */
    return 0;
}

/* ---- hardware bring-up ------------------------------------------------- */
#define CTRL1_NAND_BASE (CTRL1_ATA_IRQRDY_POL | CTRL1_DEV_RESET)
#define CTRL1_DLL_ENABLE   0x00020000u /* bit17 */
#define CTRL1_HALF_PERIOD  0x00010000u /* bit16 */

static int hw_init(int bch_mode)
{
    volatile u32 i;
    u32 v;

    stage(10);
    /* 1. GPMI clock: CLKCTRL_GPMI bit31 CLKGATE must be 0 */
    v = rd(CLKCTRL_GPMI);
    /* RM: CLKGATE(31)=1 gates all block clocks (reset value). 0 = running.
     * GPMICLK is already routed from XTAL (CLKSEQ.BYPASS_GPMI). Keep DIV as-is
     * (1 => 24 MHz) and ungate. */
    wr(CLKCTRL_GPMI, (v & ~CLKGATE_BIT) | 1u);
    for (i = 0; i < CAP_INIT; i++) if (!(rd(CLKCTRL_GPMI) & (1u << 29))) break;

    /* 2. GPMI block reset (barebox nand_mxs.c:1379; MX23 uses SFTRST here) */
    stage(11);
    if (reset_block(GPMI_CTRL0) != 0) return -1;

    /* 3. BCH: only clear CLKGATE.  No SFTRST on MX23 (errata #2847,
     *    barebox nand_mxs.c:1301-1303,1386-1389). */
    stage(12);
    /* BCH comes out of reset with SFTRST|CLKGATE (0xC0000000).  Clear BOTH
     * without pulsing SFTRST (MX23 errata #2847 forbids the pulse).  Clearing
     * only CLKGATE leaves BCH held in reset and makes every GPMI data access
     * hang. */
    wr(BCH_CTRL_CLR, 0xC0000000u);
    for (i = 0; i < CAP_INIT; i++) if (!(rd(BCH_CTRL) & 0xC0000000u)) break;
    wr(BCH_LAYOUTSELECT, 0);
    if (bch_mode) {
        /*
         * Minimal BCH layout for 2048+64, ECC8/512B, GF13, metadata 10:
         *   LAYOUT0 = NBLOCKS(3)<<24 | META(10)<<16 | ECC0(4)<<12 | 512
         *   LAYOUT1 = PAGESIZE(2112)<<16 | ECCN(4)<<12 | 512
         * (u-boot2020 mxs_nand.c:1033-1050, constants from regs-bch.h)
         */
        wr(BCH_FLASH0LAYOUT0, 0x030A2200u); /* nblocks=3, meta=10, ecc4, 512 */
        wr(BCH_FLASH0LAYOUT1, 0x08402200u); /* page=2112, eccn=4-bit, datan=512 */
        wr(BCH_CTRL_CLR, 0x1u);   /* clear stale COMPLETE_IRQ */
    }

    /* 4. APBH DMA block + channel 4 */
    stage(13);
    if (apbh_init() != 0) return -2;

    /* 5. GPMI pads to function 0 (idempotent; boot ROM left them muxed) */
    stage(14);
    pinctrl_nand();

    /* 6. conservative async timings.
     *    TIMING0 = ADDRESS_SETUP(2) | DATA_HOLD(2) | DATA_SETUP(4)
     *    (barebox nand_mxs.c:2130-2136; values chosen for any GPMI clock
     *     up to ~100 MHz: DS=4*10ns=40ns > tDS 12ns, DH=2*10ns=20ns > 5ns)
     *    TIMING1 = BUSY_TIMEOUT(0x20) in 4096-clock units. */
    stage(15);
    wr(GPMI_TIMING0, 0x00020204u);
    wr(GPMI_TIMING1, 0x0FFF0000u);

    /* 7. GPMI_CTRL1: NAND mode, IRQ polarity, device reset, no burst */
    stage(16);
    v = rd(GPMI_CTRL1);
    v &= ~(CTRL1_GPMI_MODE | CTRL1_BCH_MODE | CTRL1_BURST_EN |
           CTRL1_GANGED_RDYBUSY | CTRL1_DECOUPLE_CS);
    v |= CTRL1_NAND_BASE;   /* no BURST_EN, no DLL: GPMICLK=24MHz (period 41ns > 32ns) */
    if (bch_mode) v |= CTRL1_BCH_MODE;
    wr(GPMI_CTRL1, v);

    /* 8. clear sticky GPMI errors (DEVn_ERROR, RDY_TIMEOUT, INVALID_BUFFER) */
    stage(17);
    wr(GPMI_STAT_CLR, 0x00FFFF18u);

    stage(18);
    return 0;
}

/* ---- NAND primitives --------------------------------------------------- */
/*
 * A NAND command + address sequence is queued into one buffer and pushed by
 * a single APBH DMA operation: GPMI_CTRL0.ADDRESS = NAND_CLE |
 * ADDRESS_INCREMENT makes GPMI emit byte0 on CLE and the following bytes on
 * ALE (barebox nand_mxs.c:339-391 and xload-gpmi-nand.c:249-273).
 */
static NOINLINE int nand_send(const u8 *buf, u32 n)
{
    dma_desc_t *d = &g_desc[0];
    u32 i;

    if (n == 0u || n > 16u) return -1;
    /* keep the DMA source inside the payload region (0x3A00..0x6000) */
    memcpy(g_cmd, buf, n);
    for (i = 0; i < 15u; i++) d->pio[i] = 0;
    /* IRQ|DEC_SEM on the last (here: only) command makes the APBH set the
     * CHn_CMDCMPLT status bit and return the semaphore to 0 (xload-gpmi-nand.c
     * ends every chain with MXS_DMA_DESC_IRQ | MXS_DMA_DESC_DEC_SEM). */
    d->cmd = DMA_CMD_READ | DMA_WAIT4END | DMA_IRQ | DMA_DEC_SEM |
             DMA_NAND_LOCK | DMA_PIO_WORDS(3) | DMA_XFER(n);
    d->bar = (u32)g_cmd;
    d->pio[1] = 0;   /* COMPARE  */
    d->pio[2] = 0;   /* ECCCTRL  */
    d->pio[0] = CTRL0_CMD_WRITE | CTRL0_WORD_LENGTH | CTRL0_CS(g_cs) |
                CTRL0_ADDR_CLE | CTRL0_ADDR_INC | CTRL0_COUNT(n);
    return dma_run(d, 1);
}

static NOINLINE int nand_read(u32 dst, u32 n)
{
    dma_desc_t *d = &g_desc[0];
    u32 i;

    for (i = 0; i < 15u; i++) d->pio[i] = 0;
    d->cmd = DMA_CMD_WRITE | DMA_WAIT4END | DMA_IRQ | DMA_DEC_SEM |
             DMA_NAND_LOCK | DMA_PIO_WORDS(1) | DMA_XFER(n);
    d->bar = dst;
    d->pio[0] = CTRL0_CMD_READ | CTRL0_WORD_LENGTH | CTRL0_CS(g_cs) |
                CTRL0_ADDR_DATA | CTRL0_COUNT(n);
    return dma_run(d, 1);
}

static NOINLINE int nand_status(u8 *out)
{
    u8 b = 0x70u;
    int r = nand_send(&b, 1);
    if (r) return r;
    r = nand_read((u32)g_tmp, 1);
    if (r) return r;
    *out = rdb((u32)g_tmp);
    return 0;
}

#define CAP_RB 2000000u

/* MX23: R/B# is reported in GPMI_DEBUG[28+cs], not GPMI_STAT.READY_BUSY
 * (barebox nand_mxs.c:396-415).  Returns 0 ready, -1 timeout. */
static NOINLINE int wait_ready(u32 cs)
{
    volatile u32 i;
    for (i = 0; i < CAP_RB; i++)
        if (rd(GPMI_DEBUG) & (1u << (DEBUG_READY0_OFFSET + cs))) return 0;
    return -1;
}

static NOINLINE int nand_reset(void)
{
    u8 b = 0xFFu, st = 0;
    int i, r = nand_send(&b, 1);
    if (r) return r;
    delay_loop(600000u); /* tRST, conservative (~ms) */
    for (i = 0; i < 10; i++) {
        r = nand_status(&st);
        if (r) return r;
        if (st & 0x40u) return 0; /* status bit6 = ready */
        delay_loop(600000u);
    }
    return -1;
}

/* ---- BCH-assisted page read (MX23 reads appear to need the BCH path) -- */
static int dma_wait_ready(void)
{
    dma_desc_t *d = &g_desc[0];
    u32 i;
    for (i = 0; i < 15u; i++) d->pio[i] = 0;
    d->next = (u32)d;
    d->cmd = DMA_WAIT_READY | DMA_WAIT4END | DMA_IRQ | DMA_DEC_SEM | DMA_PIO_WORDS(1);
    d->bar = 0;
    d->pio[0] = CTRL0_WAIT_READY | CTRL0_WORD_LENGTH | CTRL0_CS(g_cs) | CTRL0_ADDR_DATA;
    return dma_run(d, 1);
}

#if 0 /* disabled to save SRAM; re-enable when needed */
/* 6-PIO-word descriptor: GPMI xfers through BCH into payload/aux addresses */
static int nand_read_bch(u32 dst, u32 aux, u32 n)
{
    dma_desc_t *d = &g_desc[0];
    u32 i;
    for (i = 0; i < 15u; i++) d->pio[i] = 0;
    d->next = (u32)d;
    d->cmd = DMA_WAIT4END | DMA_IRQ | DMA_DEC_SEM | DMA_PIO_WORDS(6);
    d->bar = 0;
    d->pio[0] = CTRL0_CMD_READ | CTRL0_WORD_LENGTH | CTRL0_CS(g_cs) | CTRL0_ADDR_DATA | CTRL0_COUNT(n);
    d->pio[1] = 0;
    /* ENABLE_ECC | ECC_CMD_DECODE | BUFFER_MASK_BCH_PAGE(0x1ff) */
    d->pio[2] = 0x000011FFu;
    d->pio[3] = n;
    d->pio[4] = dst;
    d->pio[5] = aux;
    return dma_run(d, 1);
}

static int bch_wait_complete(void)
{
    u32 i;
    for (i = 0; i < 2000000u; i++)
        if (rd(BCH_CTRL) & 0x1u) break;
    wr(BCH_CTRL_CLR, 0x1u);
    return (i == 2000000u) ? -1 : 0;
}

#endif /* disabled experiments */

/* ---- CPU PIO primitives (RM: RUN may be set by CPU write) -------------- */
static int pio_wait_idle(void)
{
    u32 i;
    for (i = 0; i < 2000000u; i++)
        if (!(rd(GPMI_CTRL0) & CTRL0_RUN)) return 0;
    return -1;
}

static int pio_cmd_write(u32 addr, u32 inc, const u8 *b, u32 n)
{
    u32 i;
    wr(GPMI_CTRL0, 0);
    wr(GPMI_CTRL0, CTRL0_CMD_WRITE | CTRL0_WORD_LENGTH | CTRL0_CS(g_cs) |
                    addr | (inc ? CTRL0_ADDR_INC : 0u) | CTRL0_COUNT(n) | CTRL0_RUN);
    for (i = 0; i < n; i++) wr(GPMI_DATA, (u32)b[i]);
    return pio_wait_idle();
}

static int pio_data_read(u32 *dst, u32 n)
{
    u32 i;
    wr(GPMI_CTRL0, 0);
    wr(GPMI_CTRL0, CTRL0_CMD_READ | CTRL0_WORD_LENGTH | CTRL0_CS(g_cs) |
                    CTRL0_ADDR_DATA | CTRL0_COUNT(n) | CTRL0_RUN);
    for (i = 0; i < n; i++) {
        dst[i] = rd(GPMI_DATA);
        if (i > 40000u) break;
    }
    return pio_wait_idle();
}

/* op 12: CPU-driven READ_AND_COMPARE - no APBH data path involved */
static void op_cpu_compare(void)
{
    u8 b[8];
    u32 i, loops = 0, sense = 0, run = 1;
    int r1, r2;

    dbg_reset();
    g_cs = CTL_COLUMN & 3u;
    if (hw_init(0) != 0) { res_set(0xFFFFFF10u, "ccmp: hw_init failed"); return; }
    b[0] = 0xFFu;
    r1 = nand_send(b, 1);
    for (i = 0; i < 600000u; i++) ;
    b[0] = 0x70u;
    r2 = nand_send(b, 1);
    stage(96);
    wr(0x8000C010u, (0x40u << 16) | 0x40u);   /* COMPARE mask/ref */
    wr(GPMI_CTRL0, CTRL0_CMD_RDCMP | CTRL0_WORD_LENGTH | CTRL0_LOCK_CS | CTRL0_CS(g_cs) |
                    CTRL0_ADDR_DATA | CTRL0_COUNT(1) | CTRL0_RUN);
    for (loops = 0; loops < 2000000u; loops++) {
        run = rd(GPMI_CTRL0) & CTRL0_RUN;
        if (!run) break;
    }
    sense = (rd(GPMI_DEBUG) >> 20) & 1u;
    stage(97);
    RES_STATUS = (u32)(r1 | r2);
    RES_EXTRA = (sense << 16) | (run & 1u);
    dbg_reset();
    dbg_str("ccmp r="); dbg_hex((u32)r1); dbg_hex((u32)r2); dbg_ch(' ');
    dbg_str("loops="); dbg_hex(loops); dbg_ch(' ');
    dbg_str("run="); dbg_hex(run); dbg_ch(' ');
    dbg_str("s="); dbg_hex(sense); dbg_ch(' ');
    dbg_str("g="); dbg_hex(rd(GPMI_CTRL0)); dbg_ch(' ');
    dbg_str("db="); dbg_hex(rd(GPMI_DEBUG));
}

/* op 13: READ_AND_COMPARE via APBH (kept as op13) - see entry switch */
static void op_read_compare_fwd(void) { (void)0; }

#if 0 /* disabled to save SRAM */
/* op 16: READ_AND_COMPARE verifies GPMI can fetch bytes from NAND (no DMA) */
static void op_read_compare(void)
{
    dma_desc_t *d = &g_desc[0];
    u8 b[8];
    u32 i, s1 = 0, s2 = 0, r1, r2, r3;

    dbg_reset();
    g_cs = CTL_COLUMN & 3u;
    if (hw_init(0) != 0) { res_set(0xFFFFFF20u, "cmp: hw_init failed"); return; }
    b[0] = 0xFFu;
    r1 = nand_send(b, 1);
    for (i = 0; i < 600000u; i++) ;
    b[0] = 0x70u;
    r2 = nand_send(b, 1);
    stage(94);

    /* compare 1: expect status bit6 (ready) SET -> mask 0x40 ref 0x40 */
    memset(&g_desc[0], 0, sizeof(dma_desc_t));
    d->next = (u32)d;
    d->cmd = DMA_WAIT4END | DMA_NAND_LOCK | DMA_IRQ | DMA_DEC_SEM | DMA_PIO_WORDS(2);
    d->bar = 0;
    d->pio[0] = CTRL0_CMD_RDCMP | CTRL0_WORD_LENGTH | CTRL0_CS(g_cs) |
                CTRL0_ADDR_DATA | CTRL0_COUNT(1);
    d->pio[1] = (0x40u << 16) | 0x40u;   /* MASK=0x40 REF=0x40 */
    r3 = dma_run(d, 1);
    s1 = (rd(GPMI_DEBUG) >> 20) & 1u;

    /* compare 2: expect bit6 CLEAR -> same byte, sense should be 1 */
    memset(&g_desc[0], 0, sizeof(dma_desc_t));
    d->next = (u32)d;
    d->cmd = DMA_WAIT4END | DMA_NAND_LOCK | DMA_IRQ | DMA_DEC_SEM | DMA_PIO_WORDS(2);
    d->bar = 0;
    d->pio[0] = CTRL0_CMD_RDCMP | CTRL0_WORD_LENGTH | CTRL0_CS(g_cs) |
                CTRL0_ADDR_DATA | CTRL0_COUNT(1);
    d->pio[1] = (0x40u << 16) | 0x00u;   /* MASK=0x40 REF=0x00 */
    {
        int r4 = dma_run(d, 1);
        s2 = (rd(GPMI_DEBUG) >> 20) & 1u;
        stage(95);
        RES_STATUS = (u32)(r1 | r2 | r3 | r4);
        RES_EXTRA = (s1 << 1) | s2;
    }
    dbg_reset();
    dbg_str("cmp r="); dbg_hex(r1); dbg_hex(r2); dbg_hex(r3); dbg_ch(' ');
    dbg_str("s="); dbg_hex((s1 << 1) | s2); dbg_ch(' ');
    dbg_str("db="); dbg_hex(rd(GPMI_DEBUG)); dbg_ch(' ');
    dbg_str("st="); dbg_hex(rd(GPMI_STAT));
}

#endif /* disabled op13/16 */

#if 0 /* READ-ONLY BUILD: write ops disabled */
/* op 3: erase one NAND block (CTL_ROW = block index) */
static void op_erase_block(u32 block)
{
    u8 b;
    int r1, r2, r3, r4;
    dma_desc_t *d = &g_desc[0];
    u32 row = block * 64u;
    dbg_reset();
    g_cs = CTL_COLUMN & 3u;
    if (g_inited != 0x5A5A1234u) { if (hw_init(0) != 0) { res_set(0xFFFFFEF0u, "er: init"); return; } g_inited = 0x5A5A1234u; }
    b = 0x60u; r1 = nand_send(&b, 1);
    g_cmd[0] = (u8)(row & 0xFFu); g_cmd[1] = (u8)((row >> 8) & 0xFFu); g_cmd[2] = (u8)((row >> 16) & 0xFFu);
    memset(&g_desc[0], 0, sizeof(dma_desc_t));
    d->next = (u32)d;
    d->cmd = DMA_CMD_READ | DMA_WAIT4END | DMA_NAND_LOCK | DMA_IRQ | DMA_DEC_SEM | DMA_PIO_WORDS(1) | DMA_XFER(3);
    d->bar = (u32)g_cmd;
    d->pio[0] = CTRL0_CMD_WRITE | CTRL0_WORD_LENGTH | CTRL0_CS(g_cs) | CTRL0_ADDR_ALE | CTRL0_COUNT(3);
    r2 = dma_run(d, 1);
    b = 0xD0u; r3 = nand_send(&b, 1);
    r4 = (int)wait_ready(g_cs);
    delay_loop(200000u);
    stage(60);
    RES_STATUS = (u32)(r1 | r2 | r3 | r4);
    RES_EXTRA = row;
    dbg_reset();
    dbg_str("erase r="); dbg_hex((u32)r1); dbg_hex((u32)r2); dbg_hex((u32)r3); dbg_hex((u32)r4);
    dbg_ch(' '); dbg_str("row="); dbg_hex(row);
}

/* op 2: program one page (CTL_ROW = page address), 2112B raw from DATA_BUF */
static void op_program_page(u32 row)
{
    u8 b;
    int r1, r2, r3, r4;
    dma_desc_t *d = &g_desc[0];
    dbg_reset();
    g_cs = CTL_COLUMN & 3u;
    if (g_inited != 0x5A5A1234u) { if (hw_init(0) != 0) { res_set(0xFFFFFEF0u, "pp: init"); return; } g_inited = 0x5A5A1234u; }
    g_cmd[0] = 0x80u; g_cmd[1] = 0x00u; g_cmd[2] = 0x00u;
    g_cmd[3] = (u8)(row & 0xFFu); g_cmd[4] = (u8)((row >> 8) & 0xFFu); g_cmd[5] = (u8)((row >> 16) & 0xFFu);
    memset(&g_desc[0], 0, sizeof(dma_desc_t));
    d->next = (u32)d;
    d->cmd = DMA_CMD_READ | DMA_WAIT4END | DMA_NAND_LOCK | DMA_IRQ | DMA_DEC_SEM | DMA_PIO_WORDS(1) | DMA_XFER(6);
    d->bar = (u32)g_cmd;
    d->pio[0] = CTRL0_CMD_WRITE | CTRL0_WORD_LENGTH | CTRL0_CS(g_cs) | CTRL0_ADDR_CLE | CTRL0_ADDR_INC | CTRL0_COUNT(6);
    r1 = dma_run(d, 1);
    memset(&g_desc[0], 0, sizeof(dma_desc_t));
    d->next = (u32)d;
    d->cmd = DMA_CMD_READ | DMA_WAIT4END | DMA_NAND_LOCK | DMA_IRQ | DMA_DEC_SEM | DMA_PIO_WORDS(1) | DMA_XFER(2112);
    d->bar = (u32)DATA_BUF;
    d->pio[0] = CTRL0_CMD_WRITE | CTRL0_WORD_LENGTH | CTRL0_CS(g_cs) | CTRL0_ADDR_DATA | CTRL0_COUNT(2112);
    r2 = dma_run(d, 1);
    b = 0x10u; r3 = nand_send(&b, 1);
    r4 = (int)wait_ready(g_cs);
    delay_loop(50000u);
    stage(61);
    RES_STATUS = (u32)(r1 | r2 | r3 | r4);
    RES_EXTRA = row;
    dbg_reset();
    dbg_str("prog r="); dbg_hex((u32)r1); dbg_hex((u32)r2); dbg_hex((u32)r3); dbg_hex((u32)r4);
    dbg_ch(' '); dbg_str("row="); dbg_hex(row);
}

#endif /* READ-ONLY BUILD */

/* op 5: page read using nand_send for commands (no chain) */
static void op_page_simple(u32 row)
{
    dma_desc_t *d = &g_desc[0];
    u8 b[8];
    int r1, r2, r3, r4;
    u32 i, v = 0;

    dbg_reset();
    g_cs = CTL_COLUMN & 3u;
    if (g_inited != 0x5A5A1234u) {
        if (hw_init(0) != 0) { res_set(0xFFFFFED0u, "ps: hw_init failed"); return; }
        g_inited = 0x5A5A1234u;
    }
    for (i = 0; i < 4u; i++) memset(&g_desc[i], 0, sizeof(dma_desc_t));
    g_tmp[0] = 0xEEu; g_tmp[1] = 0xEEu; g_tmp[2] = 0xEEu; g_tmp[3] = 0xEEu;
    g_tmp[4] = 0xEEu; g_tmp[5] = 0xEEu; g_tmp[6] = 0xEEu; g_tmp[7] = 0xEEu;
    b[0] = 0x00u; b[1] = 0x00u; b[2] = 0x00u;
    b[3] = (u8)(row & 0xFFu); b[4] = (u8)((row >> 8) & 0xFFu); b[5] = (u8)((row >> 16) & 0x03u);
    r1 = nand_send(b, 6);
    b[0] = 0x30u;
    r2 = nand_send(b, 1);
    r3 = (int)wait_ready(g_cs);
    delay_loop(2000u);
    {
        u32 cnt = (CTL_LENGTH == 0u) ? 2112u : 8u;
        u8 *dst = (CTL_LENGTH == 0u) ? (u8 *)DATA_BUF : g_tmp;
        memset(&g_desc[0], 0, sizeof(dma_desc_t));
        d->next = (u32)d;
        d->cmd = DMA_CMD_WRITE | DMA_WAIT4END | DMA_NAND_LOCK | DMA_IRQ | DMA_DEC_SEM |
                 DMA_PIO_WORDS(1) | DMA_XFER(cnt);
        d->bar = (u32)dst;
        d->pio[0] = CTRL0_CMD_READ | CTRL0_WORD_LENGTH | CTRL0_CS(g_cs) |
                    CTRL0_ADDR_DATA | CTRL0_COUNT(cnt);
        r4 = dma_run(d, 1);
    }
    for (i = 0; i < 4u; i++) v |= ((u32)rdb((u32)g_tmp + i)) << (i * 8);
    stage(79);
    RES_STATUS = (u32)(r1 | r2 | r3 | r4);
    {
        u32 nf = 0, j;
        for (j = 0; j < ((CTL_LENGTH == 0u) ? 2112u : 8u); j++)
            if (rdb(DATA_BUF + j) != 0xFFu) nf++;
        *(volatile u32 *)(RESULT + 0x200u) = nf;  /* all-0xFF page => nf==0 */
    }
    RES_EXTRA = row;   /* host polls this to know the read finished */
    dbg_reset();
    dbg_str("ps r="); dbg_hex((u32)r1); dbg_hex((u32)r2); dbg_hex((u32)r3); dbg_hex((u32)r4);
    dbg_ch(' '); dbg_str("d="); dbg_hex(v); dbg_ch(' ');
    { u32 nf = 0, j; for (j = 0; j < ((CTL_LENGTH == 0u) ? 2112u : 8u); j++) if (rdb(DATA_BUF + j) != 0xFFu) nf++; dbg_ch(' '); dbg_str("nf="); dbg_hex(nf); }
    dbg_ch(' '); dbg_str("g0="); dbg_hex(rd(GPMI_CTRL0));
}

/* op 6: READ ID (0x90 + addr0) then 4-byte DMA read */
static void op_read_id4(void)
{
    dma_desc_t *d = &g_desc[0];
    int r1, r2;
    u32 i, v = 0;

    dbg_reset();
    g_cs = CTL_COLUMN & 3u;
    if (hw_init(0) != 0) { res_set(0xFFFFFEE0u, "id: hw_init failed"); return; }
    for (i = 0; i < 4u; i++) memset(&g_desc[i], 0, sizeof(dma_desc_t));
    g_cmd[0] = 0x90u; g_cmd[1] = 0x00u; g_cmd[2] = 0; g_cmd[3] = 0;
    g_tmp[0] = 0xEEu; g_tmp[1] = 0xEEu; g_tmp[2] = 0xEEu; g_tmp[3] = 0xEEu;
    d->next = (u32)d;
    d->cmd = DMA_CMD_READ | DMA_WAIT4END | DMA_NAND_LOCK | DMA_IRQ | DMA_DEC_SEM |
             DMA_PIO_WORDS(1) | DMA_XFER(2);
    d->bar = (u32)g_cmd;
    d->pio[0] = CTRL0_CMD_WRITE | CTRL0_WORD_LENGTH | CTRL0_CS(g_cs) |
                CTRL0_ADDR_CLE | CTRL0_ADDR_INC | CTRL0_COUNT(2);
    r1 = dma_run(d, 1);
    memset(&g_desc[0], 0, sizeof(dma_desc_t));
    d->next = (u32)d;
    d->cmd = DMA_CMD_WRITE | DMA_WAIT4END | DMA_NAND_LOCK | DMA_IRQ | DMA_DEC_SEM |
             DMA_PIO_WORDS(1) | DMA_XFER(4);
    d->bar = (u32)g_tmp;
    d->pio[0] = CTRL0_CMD_READ | CTRL0_WORD_LENGTH | CTRL0_CS(g_cs) |
                CTRL0_ADDR_DATA | CTRL0_COUNT(4);
    r2 = dma_run(d, 1);
    v = (u32)g_tmp[0] | ((u32)g_tmp[1] << 8) | ((u32)g_tmp[2] << 16) | ((u32)g_tmp[3] << 24);
    stage(77);
    RES_STATUS = (u32)(r1 | r2);
    RES_EXTRA = v;
    dbg_reset();
    dbg_str("id r="); dbg_hex((u32)r1); dbg_hex((u32)r2); dbg_ch(' ');
    dbg_str("id="); dbg_hex(v); dbg_ch(' ');
    dbg_str("g0="); dbg_hex(rd(GPMI_CTRL0)); dbg_ch(' ');
    dbg_str("db="); dbg_hex(rd(GPMI_DEBUG));
}

/* op 7: read NAND status byte through the DMA data path */
static void op_status_dma(void)
{
    dma_desc_t *d = &g_desc[0];
    u8 b = 0x70u;
    int r1, r2;
    u32 i;

    dbg_reset();
    g_cs = CTL_COLUMN & 3u;
    if (hw_init(0) != 0) { res_set(0xFFFFFEF0u, "sd: hw_init failed"); return; }
    for (i = 0; i < 4u; i++) memset(&g_desc[i], 0, sizeof(dma_desc_t));
    g_tmp[0] = 0xEEu; g_tmp[1] = 0xEEu; g_tmp[2] = 0xEEu; g_tmp[3] = 0xEEu;
    r1 = nand_send(&b, 1);
    memset(&g_desc[0], 0, sizeof(dma_desc_t));
    d->next = (u32)d;
    {
        u32 cnt = (CTL_LENGTH & 0xFu) ? (CTL_LENGTH & 0xFu) : 1u;
        d->cmd = DMA_CMD_WRITE | DMA_WAIT4END | DMA_NAND_LOCK |
                 DMA_IRQ | DMA_DEC_SEM | DMA_PIO_WORDS(1) | DMA_XFER(cnt);
        d->bar = (u32)g_tmp;
        d->pio[0] = CTRL0_CMD_READ | CTRL0_WORD_LENGTH | CTRL0_CS(g_cs) |
                    CTRL0_ADDR_DATA | CTRL0_COUNT(cnt);
    }
    r2 = dma_run(d, 1);
    stage(78);
    RES_STATUS = (u32)(r1 | r2);
    RES_EXTRA = (u32)g_tmp[0] | ((u32)g_tmp[1] << 8) | ((u32)g_tmp[2] << 16) | ((u32)g_tmp[3] << 24);
    dbg_reset();
    dbg_str("sd r="); dbg_hex((u32)r1); dbg_hex((u32)r2); dbg_ch(' ');
    dbg_str("b="); dbg_hex(g_tmp[0]); dbg_ch(' ');
    dbg_str("g0="); dbg_hex(rd(GPMI_CTRL0)); dbg_ch(' ');
    dbg_str("db="); dbg_hex(rd(GPMI_DEBUG));
}

/* op 8: probe whether NAND actually goes busy after READ0+0x30 */
static void op_busy_probe(void)
{
    u8 c[8];
    u32 i, busy = 0, total = 0, first = 0xFFFFFFFFu;
    int r1, r2;

    dbg_reset();
    g_cs = CTL_COLUMN & 7u;
    if (hw_init(0) != 0) { res_set(0xFFFFFF00u, "bp: hw_init failed"); return; }
    if (CTL_LENGTH & 1u) {
        wr(GPMI_CTRL1_CLR, 0x00000008u);   /* DEV_RESET low */
        delay_loop(200000u);
        wr(GPMI_CTRL1_SET, 0x00000008u);   /* DEV_RESET high */
        delay_loop(600000u);
    }
    c[0] = 0x00u; c[1] = 0; c[2] = 0; c[3] = 0; c[4] = 0; c[5] = 0; c[6] = 0; c[7] = 0;
    r1 = nand_send(c, 6);
    c[0] = 0x30u; c[1] = 0; c[2] = 0; c[3] = 0;
    r2 = nand_send(c, 1);
    for (i = 0; i < 200000u; i++) {
        u32 dbg = rd(GPMI_DEBUG);
        total++;
        if (!(dbg & (1u << 28))) {
            if (first == 0xFFFFFFFFu) first = total;
            busy++;
        }
    }
    stage(89);
    RES_STATUS = (u32)(r1 | r2);
    RES_EXTRA = busy;
    dbg_reset();
    dbg_str("bp r="); dbg_hex((u32)r1); dbg_hex((u32)r2); dbg_ch(' ');
    dbg_str("busy="); dbg_hex(busy); dbg_ch(' ');
    dbg_str("total="); dbg_hex(total); dbg_ch(' ');
    dbg_str("first="); dbg_hex(first); dbg_ch(' ');
    dbg_str("db="); dbg_hex(rd(GPMI_DEBUG));
}

#if 0 /* disabled to save SRAM */
/* op 9: scan GPMI configurations with CPU READ_AND_COMPARE (no APBH) */
static void op_cmp_variants(void)
{
    static const u32 c0x[8] = {0, 0x04000000u, 0, 0, 0, 0x04000000u, 0, 0};
    static const u32 c1s[8] = {0, 0, 0x00030000u, 0x00030000u, 0x00035000u, 0x00030000u, 0x00080000u, 0x00030000u};
    static const u32 c1c[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    static const u32 tm0[8] = {0x00020204u, 0x00020204u, 0x00020204u, 0x00010101u, 0x00020204u, 0x00020204u, 0x00020204u, 0x00080808u};
    static const u32 csn[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    u8 b[2];
    u32 vi, i, loops, run;
    volatile u32 *q = (volatile u32 *)(DATA_BUF + 0x500u);

    dbg_reset();
    g_cs = csn[0] | (CTL_COLUMN & 3u) | (csn[0] ? 0u : 0u);

    for (vi = 0; vi < 8u; vi++) {
        g_cs = (vi == 5u) ? 1u : (CTL_COLUMN & 3u);
        if (hw_init(0) != 0) { q[vi*4] = 0xFFFFFFF0u; continue; }
        if (c1s[vi]) wr(GPMI_CTRL1_SET, c1s[vi]);
        if (c1c[vi]) wr(GPMI_CTRL1_CLR, c1c[vi]);
        wr(GPMI_TIMING0, tm0[vi]);
        b[0] = 0xFFu; nand_send(b, 1);
        for (i = 0; i < 200000u; i++) ;
        b[0] = 0x70u; nand_send(b, 1);
        wr(GPMI_COMPARE, (0x40u << 16) | 0x40u);
        wr(GPMI_CTRL0, c0x[vi] | CTRL0_CMD_RDCMP | CTRL0_WORD_LENGTH |
                        CTRL0_CS(g_cs) | CTRL0_ADDR_DATA | CTRL0_COUNT(1) | CTRL0_RUN);
        for (loops = 0; loops < 100000u; loops++) {
            run = rd(GPMI_CTRL0) & CTRL0_RUN;
            if (!run) break;
        }
        q[vi*4 + 0] = loops;
        q[vi*4 + 1] = rd(GPMI_CTRL0);
        q[vi*4 + 2] = rd(GPMI_DEBUG);
        q[vi*4 + 3] = rd(GPMI_STAT);
    }
    stage(98);
    RES_STATUS = 0;
    RES_EXTRA = q[0];
    dbg_reset();
    dbg_str("variants done");
}

#endif /* disabled op9 */

#if 0 /* disabled to save SRAM */
/* op 15: BCH (ECC) assisted page read via 6-PIO descriptor (ROM path) */
static void op_bch_read(u32 row)
{
    dma_desc_t *d = g_desc;
    u8 b[8];
    u32 i, v = 0;
    int r;

    dbg_reset();
    g_cs = CTL_COLUMN & 3u;
    if (hw_init(1) != 0) { res_set(0xFFFFFF30u, "bch: hw_init failed"); return; }
    for (i = 0; i < 6u; i++) memset(&g_desc[i], 0, sizeof(dma_desc_t));
    b[0] = 0x00u; b[1] = 0x00u; b[2] = 0x00u;
    b[3] = (u8)(row & 0xFFu); b[4] = (u8)((row >> 8) & 0xFFu); b[5] = (u8)((row >> 16) & 0x03u);
    memcpy(g_cmd, b, 6);
    g_cmd[8] = 0x30u;

    d[0].next = (u32)&d[1];
    {
        u32 ncmd = *(volatile u32 *)(g_tmp);
        d[0].cmd = DMA_CMD_READ | DMA_WAIT4END | DMA_NAND_LOCK | DMA_CHAIN |
                   DMA_PIO_WORDS(3) | DMA_XFER(ncmd);
        d[0].bar = (u32)g_cmd;
        d[0].pio[0] = CTRL0_CMD_WRITE | CTRL0_WORD_LENGTH | CTRL0_LOCK_CS |
                      CTRL0_CS(g_cs) | CTRL0_ADDR_CLE | CTRL0_ADDR_INC | CTRL0_COUNT(ncmd);
    }

    d[1].next = (u32)&d[2];
    d[1].cmd = DMA_CMD_READ | DMA_WAIT4END | DMA_NAND_LOCK | DMA_CHAIN |
               DMA_PIO_WORDS(1) | DMA_XFER(1);
    d[1].bar = (u32)(g_cmd + 8);
    d[1].pio[0] = CTRL0_CMD_WRITE | CTRL0_WORD_LENGTH | CTRL0_CS(g_cs) |
                  CTRL0_ADDR_CLE | CTRL0_COUNT(1);

    d[2].next = (u32)&d[2];
    d[2].cmd = DMA_WAIT_READY | DMA_WAIT4END | DMA_IRQ | DMA_DEC_SEM | DMA_PIO_WORDS(1);
    d[2].bar = 0;
    d[2].pio[0] = CTRL0_WAIT_READY | CTRL0_WORD_LENGTH | CTRL0_LOCK_CS | CTRL0_CS(g_cs) | CTRL0_ADDR_DATA;

    {
        volatile u32 *q = (volatile u32 *)(DATA_BUF + 0x400u);
        int r1 = dma_run(d, 3);
        q[0] = (u32)r1; q[1] = rd(GPMI_CTRL0); q[2] = rd(GPMI_DEBUG); q[3] = rd(GPMI_STAT);
        q[4] = g_last_c1; q[5] = g_last_dbg1; q[6] = g_last_i;

        for (i = 0; i < 6u; i++) memset(&d[i], 0, sizeof(dma_desc_t));
        d[0].next = (u32)&d[0];
        d[0].cmd = DMA_WAIT4END | DMA_NAND_LOCK | DMA_IRQ | DMA_DEC_SEM | DMA_PIO_WORDS(6);
        d[0].bar = 0;
        d[0].pio[0] = CTRL0_CMD_READ | CTRL0_WORD_LENGTH | CTRL0_CS(g_cs) |
                      CTRL0_ADDR_DATA | CTRL0_COUNT(2112);
        d[0].pio[1] = 0;
        d[0].pio[2] = 0x000011FFu;
        d[0].pio[3] = 2112u;
        d[0].pio[4] = (u32)DATA_BUF;
        d[0].pio[5] = (u32)(DATA_BUF + 2048u);
        r = dma_run(d, 1);
        q[8] = (u32)r; q[9] = rd(GPMI_CTRL0); q[10] = rd(GPMI_DEBUG);
        q[11] = g_last_c1; q[12] = g_last_dbg1; q[13] = g_last_i;
        if (r == 0) {
            for (i = 0; i < 2000000u; i++)
                if (rd(BCH_CTRL) & 0x1u) break;
            wr(BCH_CTRL_CLR, 0x1u);
        }
        q[14] = rd(BCH_CTRL);
    }
    for (i = 0; i < 4u; i++) v |= ((u32)rdb(DATA_BUF + i)) << (i * 8);
    stage(92);
    RES_STATUS = (u32)r;
    RES_EXTRA = v;
    dbg_reset();
    dbg_str("bchr r="); dbg_hex((u32)r); dbg_ch(' '); dbg_str("v="); dbg_hex(v);
    dbg_ch(' '); dbg_str("bc="); dbg_hex(rd(BCH_CTRL)); dbg_ch(' ');
    dbg_str("db="); dbg_hex(rd(GPMI_DEBUG));
}

#endif /* disabled op15 */

#if 0 /* disabled op14 */
/* op 14: chain: NAND READ STATUS (0x70) + 1-byte data read */
static void op_status_read(void)
{
    dma_desc_t *d = g_desc;
    int r;
    u32 i, st = 0;

    dbg_reset();
    g_cs = CTL_COLUMN & 3u;
    if (hw_init(0) != 0) { res_set(0xFFFFFF40u, "st: hw_init failed"); return; }
    for (i = 0; i < 6u; i++) memset(&g_desc[i], 0, sizeof(dma_desc_t));
    g_cmd[0] = 0x70u; g_cmd[1] = 0; g_cmd[2] = 0; g_cmd[3] = 0;
    g_tmp[0] = 0xEEu; g_tmp[1] = 0xEEu; g_tmp[2] = 0xEEu; g_tmp[3] = 0xEEu;
    d[0].next = (u32)&d[1];
    d[0].cmd = DMA_CMD_READ | DMA_WAIT4END | DMA_NAND_LOCK | DMA_CHAIN |
               DMA_PIO_WORDS(1) | DMA_XFER(4);
    d[0].bar = (u32)g_cmd;
    d[0].pio[0] = CTRL0_CMD_WRITE | CTRL0_WORD_LENGTH | CTRL0_CS(g_cs) |
                  CTRL0_ADDR_CLE | CTRL0_COUNT(1);
    d[1].next = (u32)&d[1];
    d[1].cmd = DMA_CMD_WRITE | DMA_WAIT4END | DMA_NAND_LOCK |
               DMA_IRQ | DMA_DEC_SEM | DMA_PIO_WORDS(1) | DMA_XFER(4);
    d[1].bar = (u32)g_tmp;
    d[1].pio[0] = CTRL0_CMD_READ | CTRL0_WORD_LENGTH | CTRL0_CS(g_cs) |
                  CTRL0_ADDR_DATA | CTRL0_COUNT(1);
    r = dma_run(d, 2);
    st = g_tmp[0];
    stage(90);
    RES_STATUS = (u32)r;
    RES_EXTRA = st;
    dbg_reset();
    dbg_str("stat r="); dbg_hex((u32)r); dbg_ch(' ');
    dbg_str("b="); dbg_hex(st); dbg_ch(' ');
    dbg_str("raw="); dbg_hex(rdb((u32)g_tmp)); dbg_ch(' ');
    dbg_str("db="); dbg_hex(rd(GPMI_DEBUG));
}

#endif /* disabled op14 */

#if 0 /* disabled to fit SRAM */
/* op 12: raw APB data write to GPMI (no NAND command) - checks data path */
static void op_apb_write(void)
{
    dma_desc_t *d = &g_desc[0];
    int r;
    u32 i;
    dbg_reset();
    if (hw_init(0) != 0) { res_set(0xFFFFFF60u, "apbw: hw_init failed"); return; }
    for (i = 0; i < 6u; i++) memset(&g_desc[i], 0, sizeof(dma_desc_t));
    g_cmd[0] = 0x11u; g_cmd[1] = 0x22u; g_cmd[2] = 0x33u; g_cmd[3] = 0x44u;
    d->next = (u32)d;
    d->cmd = DMA_CMD_READ | DMA_IRQ | DMA_DEC_SEM | DMA_XFER(4);
    d->bar = (u32)g_cmd;
    r = dma_run(d, 1);
    stage(88);
    RES_STATUS = (u32)r;
    RES_EXTRA = rd(GPMI_DATA);
    dbg_reset();
    dbg_str("apbw r="); dbg_hex((u32)r); dbg_ch(' ');
    dbg_str("dbg="); dbg_hex(rd(GPMI_DEBUG)); dbg_ch(' ');
    dbg_str("st="); dbg_hex(rd(GPMI_STAT));
}

/* op 11: CPU-PIO NAND ID/status test */
static void op_cpu_pio(void)
{
    u8 b[8];
    u32 i, v = 0, st = 0;
    int r1, r2, r3, r4;

    dbg_reset();
    g_cs = CTL_COLUMN & 3u;
    if (hw_init(0) != 0) { res_set(0xFFFFFF70u, "piop: hw_init failed"); return; }
    stage(85);
    b[0] = 0xFFu;
    r1 = pio_cmd_write(CTRL0_ADDR_CLE, 0, b, 1);
    for (i = 0; i < 600000u; i++) ;
    b[0] = 0x70u;
    r2 = pio_cmd_write(CTRL0_ADDR_CLE, 0, b, 1);
    r3 = pio_data_read(&st, 1);
    st = st & 0xFFu;
    b[0] = 0x90u; b[1] = 0x00u;
    r4 = pio_cmd_write(CTRL0_ADDR_CLE, 1, b, 2);
    {
        u32 tmp[4];
        u32 rr = (u32)pio_data_read(tmp, 4);
        for (i = 0; i < 4u; i++) v |= (tmp[i] & 0xFFu) << (i * 8);
        stage(86);
        RES_STATUS = (u32)(r1 | r2 | r3 | r4 | (int)rr);
        RES_EXTRA = v;
        dbg_reset();
        dbg_str("piop r="); dbg_hex((u32)r1); dbg_hex((u32)r2); dbg_hex((u32)r3); dbg_hex((u32)r4);
        dbg_ch(' '); dbg_str("st="); dbg_hex(st); dbg_ch(' ');
        dbg_str("id="); dbg_hex(v); dbg_ch(' ');
        dbg_str("g0="); dbg_hex(rd(GPMI_CTRL0)); dbg_ch(' ');
        dbg_str("db="); dbg_hex(rd(GPMI_DEBUG));
    }
}

#endif /* disabled op12/op11 */

/* Switch GPMICLK to ref_gpmi (PLL) = 480/10 = 48 MHz. */
static void clk_gpmi_48m(void)
{
    u32 i, v;
    wr(CLKCTRL_GPMI, 0x80000001u);
    wr(0x80040118u, 1u << 4);
    v = rd(0x800400F0u);
    wr(0x800400F0u, (v & 0xFFFFFF00u) | 10u);
    wr(CLKCTRL_GPMI, 0x00000001u);
    for (i = 0; i < 20000u; i++) if (!(rd(CLKCTRL_GPMI) & (1u << 29))) break;
}

#if 0 /* disabled to save SRAM for write ops */
/* op 10: RM-style descriptor chain for a raw page read (no ECC) */
static void op_chain_page(u32 row)
{
    dma_desc_t *d = g_desc;
    u8 b[8];
    int r;
    u32 i, v = 0;

    dbg_reset();
    g_cs = CTL_COLUMN & 3u;
    if (CTL_LENGTH == 48u) clk_gpmi_48m();
    if (hw_init(0) != 0) { res_set(0xFFFFFF80u, "chain: hw_init failed"); return; }
    if (CTL_LENGTH == 48u) {
        wr(GPMI_CTRL1_SET, 0x00030000u);
        wr(GPMI_TIMING0, 0x00020202u);
    }
    {
        u8 rb = 0xFFu;   /* NAND reset before building g_cmd */
        nand_send(&rb, 1);
        delay_loop(600000u);
    }
    {
        u32 ncmd = (CTL_LENGTH == 5u || CTL_LENGTH == 4u) ? (u32)(CTL_LENGTH) : 6u;
        {
            u32 col = (CTL_LENGTH & 0x8000u) ? 2048u : 0u;
            b[0] = 0x00u; b[1] = (u8)(col & 0xFFu); b[2] = (u8)((col >> 8) & 0xFFu);
        }
        b[3] = (u8)(row & 0xFFu); b[4] = (u8)((row >> 8) & 0xFFu); b[5] = (u8)((row >> 16) & 0x03u);
        memcpy(g_cmd, b, 6);
        g_cmd[8] = 0x30u;
        for (i = 0; i < 6u; i++) memset(&d[i], 0, sizeof(dma_desc_t));
        /* stash chosen command length for the descriptor setup below via g_tmp */
        *(volatile u32 *)(g_tmp) = ncmd;
    }

    /* 0: READ0 + 5 address bytes (CLE->ALE) */
    d[0].next = (u32)&d[1];
    {
        u32 ncmd = *(volatile u32 *)(g_tmp);
        d[0].cmd = DMA_CMD_READ | DMA_WAIT4END | DMA_NAND_LOCK | DMA_CHAIN |
                   DMA_PIO_WORDS(3) | DMA_XFER(ncmd);
        d[0].bar = (u32)g_cmd;
        d[0].pio[0] = CTRL0_CMD_WRITE | CTRL0_WORD_LENGTH | CTRL0_LOCK_CS |
                      CTRL0_CS(g_cs) | CTRL0_ADDR_CLE | CTRL0_ADDR_INC | CTRL0_COUNT(ncmd);
    }

    /* 1: READSTART 0x30 */
    d[1].next = (u32)&d[2];
    d[1].cmd = DMA_CMD_READ | DMA_WAIT4END | DMA_NAND_LOCK | DMA_CHAIN |
               DMA_PIO_WORDS(1) | DMA_XFER(1);
    d[1].bar = (u32)(g_cmd + 8);
    d[1].pio[0] = CTRL0_CMD_WRITE | CTRL0_WORD_LENGTH | CTRL0_LOCK_CS | CTRL0_CS(g_cs) |
                  CTRL0_ADDR_CLE | CTRL0_COUNT(1);

    /* 2: WAIT_FOR_READY - last of first run, then CPU delay before data */
    d[2].next = (u32)&d[2];
    d[2].cmd = DMA_WAIT_READY | DMA_WAIT4END | DMA_IRQ | DMA_DEC_SEM | DMA_PIO_WORDS(1);
    d[2].bar = 0;
    d[2].pio[0] = CTRL0_WAIT_READY | CTRL0_WORD_LENGTH | CTRL0_LOCK_CS | CTRL0_CS(g_cs) | CTRL0_ADDR_DATA;

    r = dma_run(d, 3);
    delay_loop(2000000u);   /* conservative tR wait (volatile loop) */

    /* 3: data-in as its own run (no WAIT4READY coupling) */
    {
        u32 wl = (CTL_LENGTH == 16u) ? 0u : CTRL0_WORD_LENGTH;
        u32 xf = (CTL_LENGTH == 16u) ? 4224u : 2112u;
        u32 cnt = 2112u;
        if (CTL_LENGTH >= 0x100u) { cnt = CTL_LENGTH & 0xFFFu; xf = cnt; }
        else if (CTL_LENGTH == 16u) { cnt = 2112u; }
        for (i = 0; i < 4u; i++) memset(&d[i], 0, sizeof(dma_desc_t));
        d[0].next = (u32)&d[0];
        d[0].cmd = DMA_CMD_WRITE | DMA_WAIT4END | DMA_NAND_LOCK |
                   DMA_IRQ | DMA_DEC_SEM | DMA_PIO_WORDS(1) | DMA_XFER(xf);
        d[0].bar = (u32)DATA_BUF;
        d[0].pio[0] = CTRL0_CMD_READ | wl | CTRL0_CS(g_cs) |
                      CTRL0_ADDR_DATA | CTRL0_COUNT(cnt);
        {
            int r2 = dma_run(d, 1);
            if (r == 0) r = r2;
        }
    }
    {
        volatile u32 *q = (volatile u32 *)(DATA_BUF + 0x300u);
        q[0] = (u32)r; q[1] = g_last_c1; q[2] = g_last_c2; q[3] = g_last_dbg1;
        q[4] = g_last_sema; q[5] = g_last_i; q[6] = rd(APBH_CH_DBG1(APBH_CH));
        q[7] = rd(GPMI_CTRL0); q[8] = rd(GPMI_DEBUG); q[9] = rd(GPMI_STAT);
        q[10] = rd(APBH_CH_CUR(APBH_CH)); q[11] = rd(APBH_CH_CMD(APBH_CH));
        q[12] = rd(APBH_CH_BAR(APBH_CH)); q[13] = rd(GPMI_CTRL1); q[14] = rd(GPMI_TIMING0);
    }
    for (i = 0; i < 4u; i++) v |= ((u32)rdb(DATA_BUF + i)) << (i * 8);
    stage(75);
    RES_STATUS = (u32)r;
    RES_EXTRA = v;
    dbg_reset();
    dbg_str("chain r="); dbg_hex((u32)r); dbg_ch(' '); dbg_str("v="); dbg_hex(v);
    dbg_ch(' '); dbg_str("g0="); dbg_hex(rd(GPMI_CTRL0)); dbg_ch(' ');
    dbg_str("db="); dbg_hex(rd(GPMI_DEBUG));
}

#endif /* disabled op10 */

#if 0 /* disabled op8 */
/* op 8: CPU-PIO data read via GPMI_DATA (0xA0) - test alternate data path */
static void op_pio_page(u32 row)
{
    u8 b[8];
    int r1, r2, r3;
    u32 i, v = 0;
    volatile u32 *dst = (volatile u32 *)DATA_BUF;
    u32 words = 2112u / 4u;

    dbg_reset();
    g_cs = 0;
    if (hw_init(0) != 0) { res_set(0xFFFFFF90u, "pio: hw_init failed"); return; }
    b[0] = 0x00u; b[1] = 0x00u; b[2] = 0x00u;
    b[3] = (u8)(row & 0xFFu); b[4] = (u8)((row >> 8) & 0xFFu); b[5] = (u8)((row >> 16) & 0x03u);
    r1 = nand_send(b, 6);
    b[0] = 0x30u;
    r2 = nand_send(b, 1);
    r3 = dma_wait_ready();
    stage(80);
    wr(GPMI_CTRL0, CTRL0_CMD_READ | CTRL0_WORD_LENGTH | CTRL0_CS(g_cs) |
                    CTRL0_ADDR_DATA | CTRL0_COUNT(2112u) | CTRL0_RUN);
    *(volatile u32 *)(DATA_BUF + 0x300u) = 0xAAAA0001u;
    for (i = 0; i < words; i++) {
        if (i > 20000u) break;
        dst[i] = rd(GPMI_DATA);
    }
    stage(81);
    for (i = 0; i < 4u; i++) v |= ((u32)rdb(DATA_BUF + i)) << (i * 8);
    RES_STATUS = (u32)(r1 | r2 | r3);
    RES_EXTRA = v;
    dbg_reset();
    dbg_str("pio r="); dbg_hex((u32)r1); dbg_hex((u32)r2); dbg_hex((u32)r3);
    dbg_ch(' '); dbg_str("v="); dbg_hex(v); dbg_ch(' ');
    dbg_str("g0="); dbg_hex(rd(GPMI_CTRL0)); dbg_ch(' ');
    dbg_str("st="); dbg_hex(rd(GPMI_STAT));
}

#endif /* op8 disabled */

#if 0 /* op7 disabled to save SRAM */
/* op 7: plain (non-BCH) page read with proper WAIT_FOR_READY sequence */
static void op_page_plain(u32 row)
{
    u8 b[8];
    int r1, r2, r3, r4;
    u32 i, v = 0;

    dbg_reset();
    g_cs = CTL_COLUMN & 3u;
    if (hw_init(0) != 0) { res_set(0xFFFFFFA0u, "plain: hw_init failed"); return; }
    b[0] = 0x00u; b[1] = 0x00u; b[2] = 0x00u;
    b[3] = (u8)(row & 0xFFu); b[4] = (u8)((row >> 8) & 0xFFu); b[5] = (u8)((row >> 16) & 0x03u);
    {
        volatile u32 *q = (volatile u32 *)(DATA_BUF + 0x200u);
        r1 = nand_send(b, 6);
        q[0] = (u32)r1; q[1] = g_last_c1; q[2] = g_last_c2; q[3] = g_last_dbg1;
        q[4] = g_last_sema; q[5] = g_last_i; q[6] = rd(GPMI_CTRL0); q[7] = rd(GPMI_DEBUG);
        b[0] = 0x30u;
        r2 = nand_send(b, 1);
        q[8] = (u32)r2; q[9] = g_last_c1; q[10] = g_last_c2; q[11] = g_last_dbg1;
        q[12] = g_last_sema; q[13] = g_last_i; q[14] = rd(GPMI_CTRL0); q[15] = rd(GPMI_DEBUG);
    }
    stage(72);
    r3 = dma_wait_ready();
    stage(73);
    {
        volatile u32 *q = (volatile u32 *)(DATA_BUF + 0x240u);
        q[0] = (u32)r3; q[1] = g_last_c1; q[2] = g_last_c2; q[3] = g_last_dbg1;
        q[4] = g_last_sema; q[5] = g_last_i; q[6] = rd(GPMI_DEBUG);
        r4 = nand_read(DATA_BUF, 2112u);
        q[8] = (u32)r4; q[9] = g_last_c1; q[10] = g_last_c2; q[11] = g_last_dbg1;
        q[12] = g_last_sema; q[13] = g_last_i; q[14] = rd(GPMI_CTRL0); q[15] = rd(GPMI_DEBUG);
        q[16] = rd(GPMI_STAT); q[17] = rd(APBH_CH_SEMA(APBH_CH));
    }
    for (i = 0; i < 4u; i++) v |= ((u32)rdb(DATA_BUF + i)) << (i * 8);
    stage(74);
    RES_STATUS = (u32)(r1 | r2 | r3 | r4);
    RES_EXTRA = v;
    dbg_reset();
    dbg_str("plain r="); dbg_hex((u32)r1); dbg_hex((u32)r2); dbg_hex((u32)r3); dbg_hex((u32)r4);
    dbg_ch(' '); dbg_str("v="); dbg_hex(v); dbg_ch(' ');
    dbg_str("g0="); dbg_hex(rd(GPMI_CTRL0)); dbg_ch(' ');
    dbg_str("db="); dbg_hex(rd(GPMI_DEBUG));
}

#endif /* op7 disabled */

#if 0 /* op6 disabled */
/* op 6: read one page via BCH (raw-ish), report first bytes */
static void op_bch_page(u32 row)
{
    u8 b[8];
    int r1, r2, r3, r4, r5 = 0;
    u32 i, v = 0;

    dbg_reset();
    g_cs = 0;
    if (hw_init(1) != 0) { res_set(0xFFFFFFB0u, "bch: hw_init failed"); return; }
    b[0] = 0x00u; b[1] = 0x00u; b[2] = 0x00u;
    b[3] = (u8)(row & 0xFFu); b[4] = (u8)((row >> 8) & 0xFFu); b[5] = (u8)((row >> 16) & 0x03u);
    r1 = nand_send(b, 6);
    b[0] = 0x30u;
    r2 = nand_send(b, 1);
    r3 = dma_wait_ready();
    r4 = nand_read_bch(DATA_BUF, DATA_BUF + 2048u, 2112u);
    if (r4 == 0) r5 = bch_wait_complete();
    for (i = 0; i < 4u; i++) v |= ((u32)rdb(DATA_BUF + i)) << (i * 8);
    stage(70);
    RES_STATUS = (u32)(r1 | r2 | r3 | r4 | r5);
    RES_EXTRA = v;
    dbg_reset();
    dbg_str("bch r="); dbg_hex((u32)r1); dbg_hex((u32)r2); dbg_hex((u32)r3); dbg_hex((u32)r4); dbg_hex((u32)r5);
    dbg_ch(' '); dbg_str("v="); dbg_hex(v); dbg_ch(' ');
    dbg_str("bc="); dbg_hex(rd(BCH_CTRL)); dbg_ch(' ');
    dbg_str("g0="); dbg_hex(rd(GPMI_CTRL0));
}

#endif /* disabled experiments */

#if 0 /* disabled op5 */
/* op 5: try READ ID on one chip select (CTL_ROW & 3) */
static void op_read_id_cs(u32 cs)
{
    u8 b[2];
    u32 i, v = 0;
    int r;

    dbg_reset();
    g_cs = cs & 3u;
    g_cs_flags = CTL_COLUMN;
    if (hw_init(0) != 0) { res_set(0xFFFFFFC1u, "cs: hw_init failed"); return; }
    {
        u32 c1 = rd(GPMI_CTRL1);
        if (g_cs_flags & 1u) c1 |= CTRL1_BCH_MODE;
        if (g_cs_flags & 2u) c1 &= ~CTRL1_DEV_RESET;
        wr(GPMI_CTRL1, c1);
    }
    b[0] = 0x90u; b[1] = 0x00u;
    r = nand_send(b, 2);
    if (r == 0) r = nand_read(DATA_BUF, 4);
    for (i = 0; i < 4u; i++) v |= ((u32)rdb(DATA_BUF + i)) << (i * 8);
    stage(50);
    RES_STATUS = (u32)r;
    RES_EXTRA = v;
    dbg_reset();
    dbg_str("cs="); dbg_hex(g_cs); dbg_ch(' ');
    dbg_str("r="); dbg_hex((u32)r); dbg_ch(' ');
    dbg_str("id="); dbg_hex(v); dbg_ch(' ');
    dbg_str("stat="); dbg_hex(rd(GPMI_STAT)); dbg_ch(' ');
    dbg_str("dbg="); dbg_hex(rd(GPMI_DEBUG)); dbg_ch(' ');
    dbg_str("c1="); dbg_hex(rd(GPMI_CTRL1));
}

#endif /* disabled op5 */

#if 0 /* disabled to save SRAM */
/* op 9: APBH channel-4 DMA self test - PIO-only descriptor, full state dump */
static void op_dma_selftest(void)
{
    dma_desc_t *d = &g_desc[0];
    volatile u32 *q = (volatile u32 *)(DATA_BUF + 0x100u);
    volatile u32 i;
    u32 r = 0xFFFFFFFFu;

    dbg_reset();
    stage(60);
    if (hw_init(0) != 0) { res_set(0xFFFFFFD0u, "dmatest: hw_init failed"); return; }
    stage(61);

    for (i = 0; i < 15u; i++) d->pio[i] = 0;
    d->next = (u32)d;
    d->cmd = DMA_IRQ | DMA_DEC_SEM | DMA_PIO_WORDS(1);  /* PIO only, no xfer */
    d->bar = 0;
    d->pio[0] = 0x12345678u;

    wr(APBH_CTRL1_CLR, APBH_CTRL1_STAT_BIT(APBH_CH));
    wr(APBH_CTRL2_CLR, APBH_CH_ERR_IRQ_BIT(APBH_CH) | APBH_CH_ERR_STAT_BIT(APBH_CH));
    wr(APBH_CTRL0_CLR, APBH_CH_RESET_BIT(APBH_CH));   /* release channel reset */
    wr(APBH_CTRL0_CLR, APBH_CH_GATE_BIT(APBH_CH));
    wr(APBH_CTRL1_SET, APBH_CTRL1_IRQEN_BIT(APBH_CH));
    wr(APBH_CH_NXT(APBH_CH), (u32)d);
    wr(APBH_CH_SEMA(APBH_CH), 1);

    for (i = 0; i < CAP_DMA; i++) {
        if (rd(APBH_CTRL1) & APBH_CTRL1_STAT_BIT(APBH_CH)) { r = 0; break; }
        if (rd(APBH_CTRL2) & (APBH_CH_ERR_IRQ_BIT(APBH_CH) |
                              APBH_CH_ERR_STAT_BIT(APBH_CH))) { r = 1; break; }
    }
    stage(62);

    q[0] = rd(APBH_CTRL0); q[1] = rd(APBH_CTRL1); q[2] = rd(APBH_CTRL2);
    q[3] = rd(APBH_CH_CUR(APBH_CH)); q[4] = rd(APBH_CH_NXT(APBH_CH));
    q[5] = rd(APBH_CH_CMD(APBH_CH)); q[6] = rd(APBH_CH_BAR(APBH_CH));
    q[7] = rd(APBH_CH_SEMA(APBH_CH)); q[8] = rd(APBH_CH_DBG1(APBH_CH));
    q[9] = rd(APBH_CH_DBG2(APBH_CH)); q[10] = rd(GPMI_CTRL0); q[11] = rd(GPMI_STAT);
    q[12] = (u32)r; q[13] = i;

    RES_STATUS = 0;
    RES_EXTRA = r;
    stage(63);
    dbg_reset();
    dbg_str("dmatest r="); dbg_hex(r);
    dbg_ch(' ');
    dbg_str("g0="); dbg_hex(rd(GPMI_CTRL0));
}

/* ---- result capture ---------------------------------------------------- */
#endif /* disabled op4 dma selftest */

static const u32 g_dump13[13] = {
    GPMI_CTRL0, GPMI_CTRL1, GPMI_TIMING0, GPMI_TIMING1, GPMI_STAT,
    GPMI_DEBUG, GPMI_VERSION, APBH_CTRL0, APBH_CTRL1,
    APBH_BASE + 0x40u,   /* ABI "APBH_DEVSEL": MX23 has no DEVSEL, this is  */
    APBH_BASE + 0x50u,   /* ABI "APBH_DMA_BURST_SIZE": ch0 NXTCMDAR       */
    CLKCTRL_GPMI, CLKCTRL_XBUS /* no APBH gate on MX23: XBUS proxy */
};

static const u32 g_dump32[32] = {
    GPMI_CTRL0, GPMI_CTRL1, GPMI_TIMING0, GPMI_TIMING1, GPMI_STAT,
    GPMI_DEBUG, GPMI_VERSION, APBH_CTRL0, APBH_CTRL1, APBH_CTRL2,
    APBH_VERSION, APBH_CH_NXT(APBH_CH), APBH_CH_SEMA(APBH_CH),
    APBH_CH_DBG1(APBH_CH), CLKCTRL_GPMI, CLKCTRL_XBUS, CLKCTRL_HBUS,
    CLKCTRL_CLKSEQ, PINCTRL_BASE + 0x100u, PINCTRL_BASE + 0x110u,
    PINCTRL_BASE + 0x150u, PINCTRL_BASE + 0x000u, BCH_CTRL, BCH_STATUS0,
    BCH_FLASH0LAYOUT0, GPMI_DATA, GPMI_BASE + 0x0D0u, GPMI_BASE + 0x0E0u,
    GPMI_BASE + 0x0F0u, GPMI_BASE + 0x100u, GPMI_ECCCTRL, APBH_CH_CMD(APBH_CH)
};

static void dump32(u32 dst)
{
    u32 i;
    u32 *p = (u32 *)dst;
    for (i = 0; i < 32u; i++) p[i] = rd(g_dump32[i]);
}

static void fill_result(void)
{
    u32 i;
    RES_REGS[0] = rd(GPMI_STAT);
    RES_REGS[1] = rd(APBH_CTRL1);
    RES_REGS[2] = rd(GPMI_CTRL0);
    RES_REGS[3] = rd(GPMI_CTRL1);
    for (i = 0; i < 13u; i++) RES_REGS[4 + i] = rd(g_dump13[i]);
    RES_REGS[17] = rd(GPMI_DATA);            /* free word 1 */
    RES_REGS[18] = rd(PINCTRL_BASE + 0x100u);/* free word 2 */
    RES_REGS[19] = rd(CLKCTRL_CLKSEQ);       /* free word 3 */

    /* last used descriptor: next, cmd, bar, pio[0..4] */
    RES_DESC[0] = g_desc[0].next;
    RES_DESC[1] = g_desc[0].cmd;
    RES_DESC[2] = g_desc[0].bar;
    for (i = 0; i < 5u; i++) RES_DESC[3 + i] = g_desc[0].pio[i];
}

/* ---- operations -------------------------------------------------------- */
#define PAGES 131072u      /* 256 MiB / 2048 B */
#define PAGE_BYTES 2112u   /* 2048 main + 64 OOB */
#define OOB_COLUMN 2048u

/* op 0: diagnostics only, no NAND command is ever issued. */
static void op_diag(void)
{
    dbg_reset();
    stage(20);

    /* pre-init state, 32 regs at 0x6000 */
    dump32(DATA_BUF);
    stage(21);

    if (hw_init(0) != 0) {
        stage(90);
        res_set(0xFFFFFFF0u, "diag: hw_init failed");
        dbg_str("stage=");
        dbg_hex(RES_STAGE);
        return;
    }

    /* post-init state, 32 regs at 0x6080 */
    stage(22);
    dump32(DATA_BUF + 0x80u);

    stage(23);
    RES_STATUS = 0;
    RES_EXTRA = rd(GPMI_VERSION);
    dbg_reset();
    dbg_str("diag ok ver=");
    dbg_hex(rd(GPMI_VERSION));
    dbg_ch(' ');
    dbg_str("stat=");
    dbg_hex(rd(GPMI_STAT));
    dbg_ch(' ');
    dbg_str("mux0=");
    dbg_hex(rd(PINCTRL_BASE + 0x100u));
    dbg_ch(' ');
    dbg_str("mux1=");
    dbg_hex(rd(PINCTRL_BASE + 0x110u));
}

#if 0 /* disabled op1/2/3 (old path) */
/* op 1: READ ID (0x90 + address 0x00), up to 8 bytes into the data buffer. */
static void op_read_id(u32 len)
{
    u8 b[2];
    u32 i, v;
    int r;

    dbg_reset();
    if (len == 0u || len > 8u) len = 4u;
    if (hw_init(0) != 0) { res_set(0xFFFFFFF1u, "id: hw_init failed"); return; }
    if (nand_reset() != 0) { res_set(0xFFFFFFF2u, "id: reset/ready failed"); return; }

    stage(30);
    b[0] = 0x90u; b[1] = 0x00u;
    r = nand_send(b, 2);
    if (r) { res_set(0xFFFFFFF3u, "id: cmd dma failed"); return; }

    stage(31);
    r = nand_read(DATA_BUF, len);
    if (r) { res_set(0xFFFFFFF4u, "id: data dma failed"); return; }

    v = 0;
    for (i = 0; i < 4u; i++) {
        if (i < len) v |= ((u32)rdb(DATA_BUF + i)) << (u32)(i * 8);
    }
    RES_STATUS = 0;
    RES_EXTRA = v;
    stage(32);
    dbg_str("id="); dbg_hex(v); dbg_ch(' ');
    dbg_str("len="); dbg_hex(len);
}

/* Build READ0 (0x00) + 5 address cycles and push READSTART (0x30). */
static int nand_read_page_cmd(u32 row, u32 column)
{
    u8 b[8];
    int r;

    b[0] = 0x00u;                       /* NAND_CMD_READ0 */
    b[1] = (u8)(column & 0xFFu);
    b[2] = (u8)((column >> 8) & 0x0Fu);
    b[3] = (u8)(row & 0xFFu);
    b[4] = (u8)((row >> 8) & 0xFFu);
    b[5] = (u8)((row >> 16) & 0x03u);
    r = nand_send(b, 6);                /* 1 command + 5 address cycles */
    if (r) return -1;

    b[0] = 0x30u;                       /* NAND_CMD_READSTART */
    r = nand_send(b, 1);
    if (r) return -2;
    return 0;
}

static void op_read_page(u32 row, u32 column, u32 len)
{
    int r;

    dbg_reset();
    if (row >= PAGES) { res_set(0xFFFFFFE0u, "page: row out of range"); return; }
    if (len == 0u || len > PAGE_BYTES) len = PAGE_BYTES;
    if (column >= PAGE_BYTES) { res_set(0xFFFFFFE1u, "page: column out of range"); return; }
    if (column + len > PAGE_BYTES) len = PAGE_BYTES - column;
    if (column == 0u && len == PAGE_BYTES) { /* full page, keep as is */ }

    if (hw_init(0) != 0) { res_set(0xFFFFFFE2u, "page: hw_init failed"); return; }
    if (nand_reset() != 0) { res_set(0xFFFFFFE3u, "page: reset/ready failed"); return; }

    stage(40);
    r = nand_read_page_cmd(row, column);
    if (r == -1) { res_set(0xFFFFFFE4u, "page: read0 dma failed"); return; }
    if (r == -2) { res_set(0xFFFFFFE5u, "page: readstart dma failed"); return; }

    stage(41);
    r = wait_ready(0);
    if (r != 0) {
        /* R/B may not be bonded on this board: fall back to a fixed delay
         * and still try the data transfer (tR of K9F2G08U0C is <= 25 us). */
        stage(42);
        delay_loop(2000000u);
    }

    stage(43);
    r = nand_read(DATA_BUF, len);
    if (r) { res_set(0xFFFFFFE6u, "page: data dma failed"); return; }

    stage(44);
    {
        u8 st = 0;
        if (nand_status(&st) == 0) {
            dbg_str("status="); dbg_hex(st); dbg_ch(' ');
        }
    }

    RES_STATUS = 0;
    RES_EXTRA = len;
    stage(45);
    dbg_str("page row="); dbg_hex(row);
    dbg_ch(' ');
    dbg_str("len="); dbg_hex(len);
    dbg_ch(' ');
    dbg_str("col="); dbg_hex(column);
}

/* op 3: OOB-only read (column 2048, up to 64 bytes) */
static void op_read_oob(u32 row, u32 len)
{
    dbg_reset();
    if (len == 0u || len > 64u) len = 64u;
    op_read_page(row, OOB_COLUMN, len);
}

#endif /* disabled op1/2/3 */

/* ---- entry ------------------------------------------------------------- */
extern u32 __bss_start[], __bss_end[];

__attribute__((section(".text.entry"), noinline, used))
void nand_payload_entry(void)
{
    u32 *p;

    /* zero .bss (the .bin image only carries .text/.rodata/.data) */
    for (p = __bss_start; p < __bss_end; p++) *p = 0;

    RES_MAGIC = 0;
    RES_STAGE = 0;
    RES_STATUS = 0xFFFFFFFFu;
    RES_EXTRA = 0;
    dbg_reset();

    if (CTL_MAGIC != PLDY_MAGIC) {
        res_set(0xFFFFFFFFu, "bad control magic");
        stage(99);
        RES_MAGIC = RES1_MAGIC;
        return;
    }

    stage(1);
    switch (CTL_OP & 0xFu) {
    case 0: op_diag(); break;
    case 1: res_set(0xFFFFFFFDu, "op disabled in build"); break;
    case 2: res_set(0xFFFFFFFDu, "op disabled in build"); break;
    case 3: res_set(0xFFFFFFFDu, "op disabled in build"); break;
    case 4: res_set(0xFFFFFFFDu, "op disabled in build"); break;
    case 10: res_set(0xFFFFFFFDu, "op disabled in build"); break;
    case 11: res_set(0xFFFFFFFDu, "op disabled in build"); break;
    case 12: op_cpu_compare(); break;
    case 14: res_set(0xFFFFFFFDu, "op disabled in build"); break;
    case 15: res_set(0xFFFFFFFDu, "op disabled in build"); break;
    case 13: res_set(0xFFFFFFFDu, "op disabled in build"); break;
    case 9: res_set(0xFFFFFFFDu, "op disabled in build"); break;
    case 8: op_busy_probe(); break;
    case 7: op_status_dma(); break;
    case 6: op_read_id4(); break;
    case 5: op_page_simple(CTL_ROW); break;
    default: res_set(0xFFFFFFFEu, "bad op"); break;
    }

    if (RES_STATUS != 0) {
        /* make sure the debug string ends and stage is final */
        if (g_dbg_len < 63u) RES_DEBUG[g_dbg_len] = 0;
    }
    fill_result();
    RES_MAGIC = RES1_MAGIC; /* written last so hosts can poll it */
}