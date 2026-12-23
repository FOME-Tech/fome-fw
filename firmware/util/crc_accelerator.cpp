#include "pch.h"

#include "crc_accelerator.h"

#include <rusefi/crc.h>

#define USE_HW_CRC_THRESHOLD 150

static std::atomic_flag crcMutex;

static bool tryAcquireCrc(size_t estimatedWorkSize) {
	// For small jobs, don't use HW at all
	if (estimatedWorkSize < USE_HW_CRC_THRESHOLD) {
		return false;
	}

	// equivalent to
	// return crcMutex.tryLock();
	return !crcMutex.test_and_set(std::memory_order_acquire);
}

static void releaseCrc() {
	// equivalent to
	// crcMutex.unlock();
	crcMutex.clear(std::memory_order_release);
}

// Only a CRC unit with a configurable polynomial register can do single bytes and reverse the bit order, which our CRC
// needs. F7 and H7 have one, F4 doesn't.
#ifdef CRC_POL_POL
#define HAS_HW_CRC TRUE
#else
#define HAS_HW_CRC FALSE
#endif

#if HAS_HW_CRC
// Call only with the CRC unit acquired
static void hwCrcStart() {
	static bool isClockEnabled = false;
	if (!isClockEnabled) {
		// Other drivers change the same RCC register
		chibios_rt::CriticalSectionLocker csl;
		rccEnableCRC(false);
		isClockEnabled = true;
	}

	CRC->INIT = 0xFFFFFFFF;
	CRC->POL = 0x04C11DB7;
	// Load the initial value
	CRC->CR = CRC_CR_RESET;
}

// Returns the CRC of everything added since hwCrcStart()
static uint32_t hwCrcAdd(const void* buf, size_t size) {
	auto data = static_cast<const uint8_t*>(buf);

	// As much as possible in words. Reversing the whole word makes the unit take the first byte in memory first.
	CRC->CR = CRC_CR_REV_OUT | CRC_CR_REV_IN_1 | CRC_CR_REV_IN_0;
	for (; size >= sizeof(uint32_t); size -= sizeof(uint32_t), data += sizeof(uint32_t)) {
		// The data may not be aligned
		uint32_t word;
		memcpy(&word, data, sizeof(word));
		CRC->DR = word;
	}

	// The rest in bytes. The size of the write to DR is how many bits get added.
	CRC->CR = CRC_CR_REV_OUT | CRC_CR_REV_IN_0;
	for (; size > 0; size--, data++) {
		*reinterpret_cast<volatile uint8_t*>(&CRC->DR) = *data;
	}

	return CRC->DR ^ 0xFFFFFFFF;
}
#endif // HAS_HW_CRC

Crc::Crc(size_t estimatedWorkSize)
	: m_acquiredExclusive(tryAcquireCrc(estimatedWorkSize)) {
#if HAS_HW_CRC
	if (m_acquiredExclusive) {
		hwCrcStart();
	}
#endif // HAS_HW_CRC
}

Crc::~Crc() {
	if (m_acquiredExclusive) {
		releaseCrc();
	}
}

void Crc::addData(const void* buf, size_t size) {
#if HAS_HW_CRC
	if (m_acquiredExclusive) {
		m_crc = hwCrcAdd(buf, size);
		return;
	}
#endif // HAS_HW_CRC

	// fall through to software CRC if hardware not available
	m_crc = crc32inc(buf, m_crc, size);
}

uint32_t Crc::getCrc() const {
	return m_crc;
}

bool checkFirmwareImageIntegrity(uintptr_t baseAddress) {
	static const size_t checksumOffset = 0x1C;

	uint8_t* start = reinterpret_cast<uint8_t*>(baseAddress);
	size_t imageSize = *reinterpret_cast<size_t*>(start + checksumOffset + 4);

	if (imageSize > 1024 * 1024) {
		// impossibly large size, invalid
		return false;
	}

	// part before checksum
	Crc crc(imageSize);
	crc.addData(start, checksumOffset);

	// part after checksum (note: size is included in the checksum!)
	crc.addData(start + checksumOffset + 4, imageSize - (checksumOffset + 4));

	uint32_t storedChecksum = *reinterpret_cast<uint32_t*>(start + checksumOffset);

	return crc.getCrc() == storedChecksum;
}
