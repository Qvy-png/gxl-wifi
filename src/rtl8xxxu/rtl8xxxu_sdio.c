// SPDX-License-Identifier: GPL-2.0
/*
 * Realtek RTL8XXXU SDIO bus glue — RTL8189ES (RTL8188E gen1 on SDIO).
 *
 * The RTL8189ES is the SDIO package variant of the RTL8188E chip; all
 * chip logic lives in the bus-independent core (8188e.c). This file only
 * provides the SDIO transport: the gen1 "command address" window encoding
 * and the sdio_driver registration.
 *
 * Address map (same scheme as RTL8723AS/rtw88 SDIO parts): every access
 * is a plain SDIO function read/write to a 17-bit command address
 *   cmd_addr = (device_id << 13) | offset
 * with the devices used here:
 *   0 = SDIO local registers (HISR/HIMR/FREE_TXPG/...)  mask 0x0FFF
 *   4/5/6 = TX FIFO HIQ/MIQ/LOQ                        mask 0x1FFF
 *   7 = RX FIFO                                        mask 0x0003
 *   8 = WLAN IOREG (the 16-bit MAC/BB/RF window)       mask 0x7FFF
 * rtl8xxxu register addresses are WLAN IOREG offsets and map 1:1 onto
 * device 8.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mmc/sdio_func.h>
#include <linux/mmc/sdio_ids.h>
#include <linux/slab.h>

#include "rtl8xxxu.h"
#include "regs.h"

#define RTL8XXXU_SDIO_DEV_SDIO_LOCAL	0x0
#define RTL8XXXU_SDIO_DEV_TX_HIQ	0x4
#define RTL8XXXU_SDIO_DEV_TX_MIQ	0x5
#define RTL8XXXU_SDIO_DEV_TX_LOQ	0x6
#define RTL8XXXU_SDIO_DEV_RX_FIFO	0x7
#define RTL8XXXU_SDIO_DEV_WLAN_IOREG	0x8

#define RTL8XXXU_SDIO_LOCAL_MSK		0x0fff
#define RTL8XXXU_SDIO_FIFO_MSK		0x1fff
#define RTL8XXXU_SDIO_IOREG_MSK		0x7fff

#define RTL8XXXU_SDIO_BLOCK_SIZE	512

/* SDIO local registers (device 0 window), shared with rtw88/sdio.h */
#define RTL8XXXU_SDIO_REG_TX_CTRL	0x0000
#define RTL8XXXU_SDIO_REG_HIMR		0x0014
#define RTL8XXXU_SDIO_REG_HISR		0x0018
#define RTL8XXXU_SDIO_REG_RX0_REQ_LEN	0x001c
#define RTL8XXXU_SDIO_REG_FREE_TXPG	0x0020

static u32 rtl8xxxu_sdio_ioreg_addr(struct rtl8xxxu_priv *priv, u16 addr)
{
	return (RTL8XXXU_SDIO_DEV_WLAN_IOREG << 13) |
	       (addr & RTL8XXXU_SDIO_IOREG_MSK);
}

/*
 * gen1 register space is little-endian byte-addressable; the vendor
 * driver uses single-byte (cmd52) accesses for 1/2/4-byte reads, which
 * works regardless of alignment and while the core is powered down.
 */
static u8 rtl8xxxu_sdio_read8(struct rtl8xxxu_priv *priv, u16 addr)
{
	struct sdio_func *func = priv->sdev;
	int err = 0;
	u8 val;

	sdio_claim_host(func);
	val = sdio_readb(func, rtl8xxxu_sdio_ioreg_addr(priv, addr), &err);
	sdio_release_host(func);
	if (err)
		dev_err_ratelimited(priv->dev,
				    "sdio read8 0x%04x failed: %d\n",
				    addr, err);
	return val;
}

static u16 rtl8xxxu_sdio_read16(struct rtl8xxxu_priv *priv, u16 addr)
{
	struct sdio_func *func = priv->sdev;
	int err = 0;
	u8 lo, hi;

	sdio_claim_host(func);
	lo = sdio_readb(func, rtl8xxxu_sdio_ioreg_addr(priv, addr), &err);
	hi = sdio_readb(func, rtl8xxxu_sdio_ioreg_addr(priv, addr) + 1, &err);
	sdio_release_host(func);
	if (err)
		dev_err_ratelimited(priv->dev,
				    "sdio read16 0x%04x failed: %d\n",
				    addr, err);
	return lo | (hi << 8);
}

static u32 rtl8xxxu_sdio_read32(struct rtl8xxxu_priv *priv, u16 addr)
{
	struct sdio_func *func = priv->sdev;
	int err = 0;
	u32 cmd = rtl8xxxu_sdio_ioreg_addr(priv, addr);
	u8 b0, b1, b2, b3;

	sdio_claim_host(func);
	b0 = sdio_readb(func, cmd, &err);
	b1 = sdio_readb(func, cmd + 1, &err);
	b2 = sdio_readb(func, cmd + 2, &err);
	b3 = sdio_readb(func, cmd + 3, &err);
	sdio_release_host(func);
	if (err)
		dev_err_ratelimited(priv->dev,
				    "sdio read32 0x%04x failed: %d\n",
				    addr, err);
	return b0 | (b1 << 8) | (b2 << 16) | (b3 << 24);
}

static int rtl8xxxu_sdio_write8(struct rtl8xxxu_priv *priv, u16 addr, u8 val)
{
	struct sdio_func *func = priv->sdev;
	int err = 0;

	sdio_claim_host(func);
	sdio_writeb(func, val, rtl8xxxu_sdio_ioreg_addr(priv, addr), &err);
	sdio_release_host(func);
	if (err)
		dev_err_ratelimited(priv->dev,
				    "sdio write8 0x%04x failed: %d\n",
				    addr, err);
	return err;
}

static int rtl8xxxu_sdio_write16(struct rtl8xxxu_priv *priv, u16 addr, u16 val)
{
	struct sdio_func *func = priv->sdev;
	int err = 0;
	u32 cmd = rtl8xxxu_sdio_ioreg_addr(priv, addr);

	sdio_claim_host(func);
	sdio_writeb(func, val & 0xff, cmd, &err);
	sdio_writeb(func, val >> 8, cmd + 1, &err);
	sdio_release_host(func);
	if (err)
		dev_err_ratelimited(priv->dev,
				    "sdio write16 0x%04x failed: %d\n",
				    addr, err);
	return err;
}

static int rtl8xxxu_sdio_write32(struct rtl8xxxu_priv *priv, u16 addr, u32 val)
{
	struct sdio_func *func = priv->sdev;
	int err = 0;
	u32 cmd = rtl8xxxu_sdio_ioreg_addr(priv, addr);

	sdio_claim_host(func);
	sdio_writeb(func, val & 0xff, cmd, &err);
	sdio_writeb(func, (val >> 8) & 0xff, cmd + 1, &err);
	sdio_writeb(func, (val >> 16) & 0xff, cmd + 2, &err);
	sdio_writeb(func, (val >> 24) & 0xff, cmd + 3, &err);
	sdio_release_host(func);
	if (err)
		dev_err_ratelimited(priv->dev,
				    "sdio write32 0x%04x failed: %d\n",
				    addr, err);
	return err;
}

/* SDIO local independent-power-save control (vendor: SDIO_REG_HSUS_CTRL) */
#define RTL8XXXU_SDIO_LOCAL_IPS_CTRL	0x0086
#define  RTL8XXXU_SDIO_IPS_EXIT		BIT(0)
#define  RTL8XXXU_SDIO_IPS_READY	BIT(1)
#define RTL8XXXU_SDIO_LOCAL_HRPWM1	0x0080

/*
 * Bring the chip out of its SDIO power-on default so the MAC core and the
 * firmware download FIFO respond. This replicates the vendor driver's
 * card-enable flow for RTL8188E SDIO (_CardEnable ->
 * HalPwrSeqCmdParsing(Rtl8188E_NIC_ENABLE_FLOW),
 * hal/rtl8188e/sdio/sdio_halinit.c + Hal8188EPwrSeq.c):
 *  - unlock the ISO/CLK/power control registers (RSV_CTRL 0x1C = 0x00)
 *  - CARDDIS_TO_CARDEMU: drop the SDIO local suspend request
 *    (HSUS_CTRL 0x86 bit 0 = 0), wait for the local power-state bit
 *    (bit 1) to come up, clear the WL-suspend bits (0x04[12:11])
 *  - CARDEMU_TO_ACT: wait for power ready (0x04[17]), reset the baseband
 *    (0x02[1:0] = 0), schmitt trigger (0x24[23]), disable HWPDN
 *    (0x04[15]), disable WL suspend (0x04[12:11]), software power-on
 *    pulse (0x04[8] = 1, poll to 0), LDO normal mode (0x20[20] = 0)
 * All steps are byte (cmd52) accesses, which the vendor also uses here
 * because they must work while the MAC core is still powered down.
 */
static int rtl8xxxu_sdio_exit_suspend(struct rtl8xxxu_priv *priv)
{
	struct sdio_func *func = priv->sdev;
	u32 ips = (RTL8XXXU_SDIO_DEV_SDIO_LOCAL << 13) |
		  RTL8XXXU_SDIO_LOCAL_IPS_CTRL;
	unsigned long timeout;
	int ret = 0;
	u8 val;
	int err = 0;

	sdio_claim_host(func);

	sdio_writeb(func, 0x00,
		    rtl8xxxu_sdio_ioreg_addr(priv, REG_RSV_CTRL), &err);
	if (err) {
		dev_err(&func->dev, "RSV_CTRL unlock failed: %d\n", err);
		ret = -EIO;
		goto out;
	}

	val = sdio_readb(func, ips, &err);
	if (err) {
		dev_err(&func->dev, "local IPS ctrl read failed: %d\n", err);
		ret = -EIO;
		goto out;
	}
	sdio_writeb(func, val & ~RTL8XXXU_SDIO_IPS_EXIT, ips, &err);
	if (err) {
		dev_err(&func->dev, "local IPS exit write failed: %d\n", err);
		ret = -EIO;
		goto out;
	}

	timeout = jiffies + msecs_to_jiffies(500);
	for (;;) {
		val = sdio_readb(func, ips, &err);
		if (err || (val & RTL8XXXU_SDIO_IPS_READY))
			break;
		if (time_after(jiffies, timeout)) {
			dev_err(&func->dev,
				"timeout waiting for SDIO local power ready (0x%02x)\n",
				val);
			ret = -ETIMEDOUT;
			goto out;
		}
		usleep_range(100, 200);
	}
	if (err) {
		dev_err(&func->dev, "local IPS poll failed: %d\n", err);
		ret = -EIO;
		goto out;
	}

#define SDIO_IORB(a) sdio_readb(func, rtl8xxxu_sdio_ioreg_addr(priv, (a)), &err)
#define SDIO_IOWB(a, v) \
	sdio_writeb(func, (v), rtl8xxxu_sdio_ioreg_addr(priv, (a)), &err)

	/* CARDDIS_TO_CARDEMU tail: 0x04[12:11] = 0 (disable WL suspend) */
	val = SDIO_IORB(0x0005);
	SDIO_IOWB(0x0005, val & ~BIT(3) & ~BIT(4));

	/* CARDEMU_TO_ACT: wait till 0x04[17] = 1 (power ready) */
	timeout = jiffies + msecs_to_jiffies(500);
	for (;;) {
		val = SDIO_IORB(0x0006);
		if (err || (val & BIT(1)))
			break;
		if (time_after(jiffies, timeout)) {
			dev_warn(&func->dev,
				 "timeout waiting for MAC power ready (0x%02x), continuing\n",
				 val);
			break;
		}
		usleep_range(100, 200);
	}

	/* 0x02[1:0] = 0 (reset baseband) */
	val = SDIO_IORB(0x0002);
	SDIO_IOWB(0x0002, val & ~(BIT(0) | BIT(1)));
	/* 0x24[23] = 1 (schmitt trigger) */
	val = SDIO_IORB(0x0026);
	SDIO_IOWB(0x0026, val | BIT(7));
	/* 0x04[15] = 0 (disable HWPDN, power controlled by driver) */
	val = SDIO_IORB(0x0005);
	SDIO_IOWB(0x0005, val & ~BIT(7));
	/* 0x04[12:11] = 0 (disable WL suspend) */
	val = SDIO_IORB(0x0005);
	SDIO_IOWB(0x0005, val & ~BIT(3) & ~BIT(4));
	/* 0x04[8] = 1, then poll until it returns 0 (SW power-on) */
	val = SDIO_IORB(0x0005);
	SDIO_IOWB(0x0005, val | BIT(0));
	timeout = jiffies + msecs_to_jiffies(500);
	for (;;) {
		val = SDIO_IORB(0x0005);
		if (err || !(val & BIT(0)))
			break;
		if (time_after(jiffies, timeout)) {
			dev_warn(&func->dev,
				 "timeout in SW power-on pulse (0x%02x), continuing\n",
				 val);
			break;
		}
		usleep_range(100, 200);
	}
	/* 0x20[20] = 0 (LDO normal mode) */
	val = SDIO_IORB(0x0023);
	SDIO_IOWB(0x0023, val & ~BIT(4));

	if (err) {
		dev_err(&func->dev, "MAC card-enable flow failed: %d\n", err);
		ret = -EIO;
	}
#undef SDIO_IORB
#undef SDIO_IOWB
out:
	sdio_release_host(func);
	return ret;
}

/*
 * Vendor RTL8188E SDIO runs this immediately before the firmware page
 * loop (rtl8188e_hal_init, HAL_INIT_STAGES_DOWNLOAD_FW):
 *  - SDIO local TX_CTRL (0x0000) = 0x02: enable Rx DMA timer masking
 *  - SDIO local HRPWM1 (0x0080) = 0x00: no host power request pending
 */
static void rtl8xxxu_sdio_pre_fw_download(struct rtl8xxxu_priv *priv)
{
	struct sdio_func *func = priv->sdev;
	u32 base = RTL8XXXU_SDIO_DEV_SDIO_LOCAL << 13;
	int err = 0;

	sdio_claim_host(func);
	sdio_writeb(func, 0x02, base + RTL8XXXU_SDIO_REG_TX_CTRL, &err);
	if (err)
		dev_err(&func->dev, "SDIO TX_CTRL write failed: %d\n", err);
	sdio_writeb(func, 0x00, base + RTL8XXXU_SDIO_LOCAL_HRPWM1, &err);
	if (err)
		dev_err(&func->dev, "SDIO HRPWM1 write failed: %d\n", err);
	sdio_release_host(func);
}

/* Vendor retry count for flaky cmd53 IO (SD_IO_TRY_CNT in rtw_io.h). */
#define RTL8XXXU_SDIO_IO_TRY_CNT	8

/*
 * Block write via cmd53 to the WLAN IOREG window. The 8051 firmware
 * download FIFO (REG_FW_START_ADDRESS) lives in this window, so this is
 * also the firmware-transfer path.
 *
 * Transport replicates the vendor driver exactly (hal/rtl8188e
 * _BlockWrite -> rtw_write32 -> sdio_write32 -> _sd_write32 in
 * os_dep/linux/sdio_ops_linux.c): 4-byte chunks through the byte-mode
 * cmd53 path (sdio_writel is sdio_memcpy_toio with count 4), each
 * chunk retried up to SD_IO_TRY_CNT times because these writes fail
 * intermittently on real hardware, and a byte-wise cmd52 tail for the
 * unaligned remainder (sd_write8). Large bursts (64-byte chunks, no
 * retry) were measured to CRC-fail (-EILSEQ from the host's data-phase
 * CRC check) on the test bench board; small retried writes are the
 * pattern the vendor ships and that proven-working boxes use.
 */
static int rtl8xxxu_sdio_write_block(struct rtl8xxxu_priv *priv, u16 addr,
				     u8 *buf, u16 len)
{
	struct sdio_func *func = priv->sdev;
	u32 cmd = rtl8xxxu_sdio_ioreg_addr(priv, addr);
	int err = 0;
	int i, j, n;

	sdio_claim_host(func);

	for (i = 0; i < len; i += 4) {
		u32 chunk = min_t(int, 4, len - i);

		if (chunk == 4) {
			u32 val = get_unaligned_le32(buf + i);

			err = -EIO;
			for (j = 0; j < RTL8XXXU_SDIO_IO_TRY_CNT; j++) {
				err = sdio_memcpy_toio(func, cmd + i,
						       (u8 *)&val, 4);
				if (!err)
					break;
			}
		} else {
			/* Tail: byte-wise cmd52 writes (vendor sd_write8). */
			err = 0;
			for (n = 0; n < chunk; n++) {
				sdio_writeb(func, buf[i + n], cmd + i + n,
					    &err);
				if (err)
					break;
			}
		}

		if (err) {
			dev_err_ratelimited(priv->dev,
					    "sdio write_block 0x%04x+%d failed: %d\n",
					    addr, i, err);
			break;
		}
	}

	sdio_release_host(func);

	return err ? err : len;
}

static const struct rtl8xxxu_bus_ops rtl8xxxu_sdio_bus_ops = {
	.read8 = rtl8xxxu_sdio_read8,
	.read16 = rtl8xxxu_sdio_read16,
	.read32 = rtl8xxxu_sdio_read32,
	.write8 = rtl8xxxu_sdio_write8,
	.write16 = rtl8xxxu_sdio_write16,
	.write32 = rtl8xxxu_sdio_write32,
	.write_block = rtl8xxxu_sdio_write_block,
	.pre_fw_download = rtl8xxxu_sdio_pre_fw_download,
};

static int rtl8xxxu_sdio_probe(struct sdio_func *func,
			       const struct sdio_device_id *id)
{
	struct ieee80211_hw *hw;
	struct rtl8xxxu_priv *priv;
	int ret;

	dev_info(&func->dev, "RTL8XXXU SDIO probe (%04x:%04x)\n",
		 func->vendor, func->device);

	hw = rtl8xxxu_alloc_hw();
	if (!hw)
		return -ENOMEM;

	priv = hw->priv;
	priv->sdev = func;
	priv->dev = &func->dev;
	priv->bus_ops = &rtl8xxxu_sdio_bus_ops;
	priv->fops = (struct rtl8xxxu_fileops *)id->driver_data;
	/*
	 * SDIO parts expose the three gen1 TX FIFO windows (HIQ/MIQ/LOQ)
	 * in place of USB bulk endpoints; report them as three "out
	 * endpoints" so the common identify path enables all TX queues.
	 */
	priv->nr_out_eps = 3;

	sdio_claim_host(func);
	ret = sdio_enable_func(func);
	if (ret) {
		sdio_release_host(func);
		dev_err(&func->dev, "failed to enable SDIO func: %d\n", ret);
		goto free_hw;
	}
	ret = sdio_set_block_size(func, RTL8XXXU_SDIO_BLOCK_SIZE);
	if (ret)
		dev_warn(&func->dev, "block size change failed: %d\n", ret);
	sdio_release_host(func);

	ret = rtl8xxxu_sdio_exit_suspend(priv);
	if (ret)
		goto disable;

	/*
	 * W3b DIAG: data-phase discrimination test. cmd50/52 (no data
	 * phase) work on the bench board while every data-phase write
	 * CRC-fails (-EILSEQ); a cmd53 byte-mode read tells us whether
	 * the data lines (DAT0-3) are dead in both directions (read
	 * also fails -> bus/hardware) or only the write direction
	 * (read OK -> chip RX-to-host path dead). Read-only, no state
	 * change; remove before the upstream series.
	 */
	{
		u8 tmp[4] = {0};
		int derr = 0;

		sdio_claim_host(func);
		derr = sdio_memcpy_fromio(func, tmp,
					  rtl8xxxu_sdio_ioreg_addr(priv, 0x0000),
					  4);
		sdio_release_host(func);
		dev_info(&func->dev,
			 "DIAG cmd53 read IOREG@0x0000: err=%d val=%02x %02x %02x %02x\n",
			 derr, tmp[0], tmp[1], tmp[2], tmp[3]);
	}

	sdio_set_drvdata(func, hw);

	ret = rtl8xxxu_core_probe(priv);
	if (ret)
		goto disable;

	return 0;

disable:
	sdio_claim_host(func);
	sdio_disable_func(func);
	sdio_release_host(func);
	sdio_set_drvdata(func, NULL);
free_hw:
	kfree(priv->fw_data);
	mutex_destroy(&priv->usb_buf_mutex);
	mutex_destroy(&priv->syson_indirect_access_mutex);
	mutex_destroy(&priv->h2c_mutex);
	ieee80211_free_hw(hw);

	return ret;
}

static void rtl8xxxu_sdio_remove(struct sdio_func *func)
{
	struct ieee80211_hw *hw = sdio_get_drvdata(func);
	struct rtl8xxxu_priv *priv = hw->priv;

	rtl8xxxu_core_remove(priv);

	sdio_set_drvdata(func, NULL);

	sdio_claim_host(func);
	sdio_disable_func(func);
	sdio_release_host(func);

	kfree(priv->fw_data);
	mutex_destroy(&priv->usb_buf_mutex);
	mutex_destroy(&priv->syson_indirect_access_mutex);
	mutex_destroy(&priv->h2c_mutex);
	ieee80211_free_hw(hw);
}

static const struct sdio_device_id rtl8xxxu_sdio_table[] = {
	{
		SDIO_DEVICE(SDIO_VENDOR_ID_REALTEK, 0x8179),
		.driver_data = (kernel_ulong_t)&rtl8188eu_fops,
	},
	{ /* sentinel */ }
};
MODULE_DEVICE_TABLE(sdio, rtl8xxxu_sdio_table);

static struct sdio_driver rtl8xxxu_sdio_driver = {
	.name = "rtl8xxxu_sdio",
	.id_table = rtl8xxxu_sdio_table,
	.probe = rtl8xxxu_sdio_probe,
	.remove = rtl8xxxu_sdio_remove,
};

int rtl8xxxu_sdio_register(void)
{
	return sdio_register_driver(&rtl8xxxu_sdio_driver);
}

void rtl8xxxu_sdio_unregister(void)
{
	sdio_unregister_driver(&rtl8xxxu_sdio_driver);
}
