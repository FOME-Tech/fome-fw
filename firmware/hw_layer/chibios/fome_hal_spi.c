/**
 * @file fome_hal_spi.c
 *
 * ChibiOS's hal_spi.c, unmodified, with two changes to how transfers are done:
 *
 * - On H7, the SPI peripheral is reset before every DMA transfer. Without that, a DMA receive can start with a stale
 *   extra byte, which shifts all of the data: see https://github.com/rusefi/rusefi/issues/2395
 *   The symptom and the workaround match an erratum of ST's: "Spurious DMA Rx transaction after simplex Tx traffic".
 *   ST only describes it after a simplex transmission, and ChibiOS always uses full duplex. But we have seen it happen
 *   anyway, so that's no reason to remove this.
 *
 * - spiSend(), spiReceive(), spiExchange() and spiIgnore() poll for small transfers instead of using DMA. For a few
 *   bytes that's almost free, compared to setting up DMA, taking an interrupt and switching threads twice. It also
 *   avoids doing DMA to small buffers on the stack.
 */

// Before the names below are redefined, so that the declarations keep their real names
#include "hal.h"

#if HAL_USE_SPI

#include "fome_hal_spi.h"

// ChibiOS 21.11's version of the driver returns a status, 20.3's doesn't
#ifdef HAL_LLD_SELECT_SPI_V2
#define SPI_RESULT msg_t
#define SPI_RETURN_OK return MSG_OK
#else
#define SPI_RESULT void
#define SPI_RETURN_OK return
#endif

void fomeSpiReset(SPIDriver* spi) {
#if STM32_SPI_USE_SPI1
	if (spi == &SPID1) {
		rccResetSPI1();
	}
#endif // STM32_SPI_USE_SPI1

#if STM32_SPI_USE_SPI2
	if (spi == &SPID2) {
		rccResetSPI2();
	}
#endif // STM32_SPI_USE_SPI2

#if STM32_SPI_USE_SPI3
	if (spi == &SPID3) {
		rccResetSPI3();
	}
#endif // STM32_SPI_USE_SPI3

#if STM32_SPI_USE_SPI4
	if (spi == &SPID4) {
		rccResetSPI4();
	}
#endif // STM32_SPI_USE_SPI4

#if STM32_SPI_USE_SPI5
	if (spi == &SPID5) {
		rccResetSPI5();
	}
#endif // STM32_SPI_USE_SPI5

#if STM32_SPI_USE_SPI6
	if (spi == &SPID6) {
		rccResetSPI6();
	}
#endif // STM32_SPI_USE_SPI6
}

// Every DMA transfer starts here, with the kernel locked
static void prepareForDma(SPIDriver* spi) {
#ifdef STM32H7XX
	fomeSpiReset(spi);
	// The driver has already been started, so this only sets up the peripheral's registers again
	spi_lld_start(spi);
#else
	(void)spi;
#endif
}

// A macro isn't expanded again inside itself, so these call the real functions
#define spi_lld_ignore(spi, n) (prepareForDma(spi), spi_lld_ignore(spi, n))
#define spi_lld_exchange(spi, n, txbuf, rxbuf) (prepareForDma(spi), spi_lld_exchange(spi, n, txbuf, rxbuf))
#define spi_lld_send(spi, n, txbuf) (prepareForDma(spi), spi_lld_send(spi, n, txbuf))
#define spi_lld_receive(spi, n, rxbuf) (prepareForDma(spi), spi_lld_receive(spi, n, rxbuf))

#define spiIgnore chibios_spiIgnore
#define spiExchange chibios_spiExchange
#define spiSend chibios_spiSend
#define spiReceive chibios_spiReceive

#include "hal/src/hal_spi.c"

#undef spiIgnore
#undef spiExchange
#undef spiSend
#undef spiReceive

// The longest transfer to poll. An SD card's longest, apart from its data blocks, is 16 bytes.
#define SPI_POLL_MAX_SIZE 16

// What to send when there's nothing to send: SD cards need this, and ChibiOS's DMA transfers send it too
#define SPI_POLL_FILLER 0xFF

static bool shouldPoll(const SPIDriver* spi, size_t n) {
	// The buffers are only bytes if the frames are 8 bits or less
#ifdef STM32H7XX
	const bool isBytes = (spi->config->cfg1 & SPI_CFG1_DSIZE_Msk) < 8;
#else
	const bool isBytes = (spi->rxdmamode & STM32_DMA_CR_PSIZE_MASK) == STM32_DMA_CR_PSIZE_BYTE;
#endif

	return isBytes && n <= SPI_POLL_MAX_SIZE;
}

// Either buffer can be null
static void pollTransfer(SPIDriver* spi, size_t n, const uint8_t* txbuf, uint8_t* rxbuf) {
	osalDbgAssert(spi->state == SPI_READY, "not ready");

	for (size_t i = 0; i < n; i++) {
		uint8_t rx = spiPolledExchange(spi, txbuf ? txbuf[i] : SPI_POLL_FILLER);

		if (rxbuf) {
			rxbuf[i] = rx;
		}
	}
}

SPI_RESULT spiIgnore(SPIDriver* spi, size_t n) {
	if (!shouldPoll(spi, n)) {
		return chibios_spiIgnore(spi, n);
	}

	pollTransfer(spi, n, NULL, NULL);
	SPI_RETURN_OK;
}

SPI_RESULT spiExchange(SPIDriver* spi, size_t n, const void* txbuf, void* rxbuf) {
	if (!shouldPoll(spi, n)) {
		return chibios_spiExchange(spi, n, txbuf, rxbuf);
	}

	pollTransfer(spi, n, txbuf, rxbuf);
	SPI_RETURN_OK;
}

SPI_RESULT spiSend(SPIDriver* spi, size_t n, const void* txbuf) {
	if (!shouldPoll(spi, n)) {
		return chibios_spiSend(spi, n, txbuf);
	}

	pollTransfer(spi, n, txbuf, NULL);
	SPI_RETURN_OK;
}

SPI_RESULT spiReceive(SPIDriver* spi, size_t n, void* rxbuf) {
	if (!shouldPoll(spi, n)) {
		return chibios_spiReceive(spi, n, rxbuf);
	}

	pollTransfer(spi, n, NULL, rxbuf);
	SPI_RETURN_OK;
}

#endif // HAL_USE_SPI
