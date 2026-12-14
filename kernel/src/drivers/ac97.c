/* Intel AC'97 driver (ADR 0014). Mixer registers behind BAR0 (NAM),
 * bus master behind BAR1 (NABM), both I/O ports. Only PCM out is used,
 * with a ring of 32 DMA buffers and no interrupt: the buffer being
 * played is read from the hardware when data is written. */
#include "drivers/ac97.h"

#include "arch/x86_64/cpu.h"
#include "arch/x86_64/io.h"
#include "console/console.h"
#include "drivers/pci.h"
#include "lib/string.h"
#include "mm/pmm.h"

#define NBUF 32
#define BUF_BYTES 4096u

/* NAM (mixer) registers */
#define NAM_RESET 0x00
#define NAM_MASTER 0x02
#define NAM_PCM_OUT 0x18
#define NAM_DAC_RATE 0x2C
/* NABM registers, PCM out channel at 0x10 */
#define PO_BDBAR 0x10
#define PO_CIV 0x14
#define PO_LVI 0x15
#define PO_SR 0x16
#define PO_CR 0x1B
#define GLOB_CNT 0x2C
#define SR_DCH 0x01 /* DMA halted */
#define CR_RUN 0x01
#define CR_RESET 0x02

struct bd {
    uint32_t addr;
    uint16_t samples; /* 16-bit samples, both channels counted */
    uint16_t flags;   /* bit 14: on underrun play silence */
};

static uint16_t nam, nabm;
static bool present, started;
static struct bd *bdl;
static uint64_t buf_phys[NBUF];
static unsigned head;   /* buffer being filled */
static size_t partial;  /* bytes already in it */

static inline void outw(uint16_t port, uint16_t v) { __asm__ volatile("outw %0, %1" : : "a"(v), "Nd"(port)); }

static void spin(unsigned n)
{
    for (volatile unsigned i = 0; i < n; i++) {
    }
}

bool ac97_present(void) { return present; }

bool ac97_init(void)
{
    const struct pci_device *d = pci_find(0x8086, 0x2415);
    if (d == NULL) {
        klog("[audio] no AC'97 device\n");
        return false;
    }
    nam = (uint16_t)(pci_read32(d, 0x10) & ~3u);
    nabm = (uint16_t)(pci_read32(d, 0x14) & ~3u);
    pci_write16(d, 0x04, (uint16_t)(pci_read16(d, 0x04) | 0x5)); /* I/O + bus master */

    outl((uint16_t)(nabm + GLOB_CNT), 0x2); /* leave cold reset */
    spin(1000000);
    outw((uint16_t)(nam + NAM_RESET), 0);
    spin(100000);
    outw((uint16_t)(nam + NAM_MASTER), 0x0000);  /* 0 dB, unmuted */
    outw((uint16_t)(nam + NAM_PCM_OUT), 0x0808); /* 0 dB */
    outw((uint16_t)(nam + NAM_DAC_RATE), 48000);

    uint64_t bdl_phys = pmm_alloc();
    if (bdl_phys == 0 || bdl_phys >= 0x100000000ull) {
        klog("[audio] no DMA memory below 4 GiB\n");
        return false;
    }
    bdl = phys_to_virt(bdl_phys);
    memset(bdl, 0, PAGE_SIZE);
    for (int i = 0; i < NBUF; i++) {
        buf_phys[i] = pmm_alloc();
        if (buf_phys[i] == 0 || buf_phys[i] >= 0x100000000ull) {
            klog("[audio] no DMA memory below 4 GiB\n");
            return false;
        }
        memset(phys_to_virt(buf_phys[i]), 0, BUF_BYTES);
        bdl[i].addr = (uint32_t)buf_phys[i];
        bdl[i].samples = BUF_BYTES / 2;
        bdl[i].flags = 1u << 14;
    }
    outb((uint16_t)(nabm + PO_CR), CR_RESET);
    for (int i = 0; i < 100000 && (inb((uint16_t)(nabm + PO_CR)) & CR_RESET); i++) {
    }
    outl((uint16_t)(nabm + PO_BDBAR), (uint32_t)bdl_phys);
    present = true;
    klog("[audio] AC'97 at I/O %x/%x, 48000 Hz 16-bit stereo, %u buffers of %u bytes\n",
         (unsigned)nam, (unsigned)nabm, NBUF, BUF_BYTES);
    return true;
}

static bool running(void)
{
    return started && !(inb((uint16_t)(nabm + PO_SR)) & SR_DCH);
}

/* Hand buffer `head` to the hardware. */
static void submit(void)
{
    outb((uint16_t)(nabm + PO_LVI), (uint8_t)head);
    if (!running()) {
        if (!started) {
            started = true;
        }
        outw((uint16_t)(nabm + PO_SR), 0x1C); /* clear status bits */
        outb((uint16_t)(nabm + PO_CR), CR_RUN);
    }
    head = (head + 1) % NBUF;
    partial = 0;
}

static bool can_fill(void)
{
    if (!running()) {
        return true;
    }
    return head != inb((uint16_t)(nabm + PO_CIV));
}

size_t ac97_write(const void *data, size_t len)
{
    if (!present) {
        return 0;
    }
    uint64_t flags = cpu_save_flags_cli();
    if (!running() && started && partial == 0) {
        /* After an underrun the hardware sits on the last buffer: go on
         * from the one after it. */
        head = (inb((uint16_t)(nabm + PO_CIV)) + 1u) % NBUF;
    }
    if (len == 0) {
        if (partial > 0) {
            memset((uint8_t *)phys_to_virt(buf_phys[head]) + partial, 0, BUF_BYTES - partial);
            submit();
        }
        cpu_restore_flags(flags);
        return 0;
    }
    size_t done = 0;
    while (done < len && can_fill()) {
        size_t n = BUF_BYTES - partial;
        if (n > len - done) {
            n = len - done;
        }
        memcpy((uint8_t *)phys_to_virt(buf_phys[head]) + partial, (const uint8_t *)data + done, n);
        partial += n;
        done += n;
        if (partial == BUF_BYTES) {
            submit();
        }
    }
    cpu_restore_flags(flags);
    return done;
}
