/**
 * @file test_mass_storage_scsi.cpp
 *
 * Tests the SCSI layer of USB mass storage, against a fake block device and a fake USB transport that can both fail
 * part way through a command.
 */

#include "pch.h"

#include "hal.h"
#include "mass_storage/lib_scsi/lib_scsi.h"

#include <array>
#include <cstring>
#include <vector>

using ::testing::ElementsAre;
using ::testing::IsEmpty;

namespace {
constexpr size_t blockSize = 512;
constexpr uint32_t blockCount = 16;
constexpr int never = -1;

using Block = std::array<uint8_t, blockSize>;

Block filledBlock(uint8_t value) {
	Block block;
	block.fill(value);
	return block;
}

// What's on the card before each test: every block is different
Block originalBlock(uint32_t lba) {
	return filledBlock(0x10 + lba);
}

// What the PC sends in the nth block of a write
Block sentBlock(uint32_t n) {
	return filledBlock(0xA0 + n);
}

struct FakeCard : BaseBlockDevice {
	std::vector<Block> blocks;

	// Every block that somebody tried to read or write, including the attempts that failed
	std::vector<uint32_t> reads;
	std::vector<uint32_t> writes;

	int failReadLba = never;
	int failWriteLba = never;
	bool inserted = true;
	bool writeProtected = false;

	FakeCard();
};

FakeCard& card(void* instance) {
	return *static_cast<FakeCard*>(static_cast<BaseBlockDevice*>(instance));
}

bool cardRead(void* instance, uint32_t lba, uint8_t* buffer, uint32_t n) {
	EXPECT_EQ(n, 1u);
	card(instance).reads.push_back(lba);
	if (lba >= blockCount || (int)lba == card(instance).failReadLba) {
		return HAL_FAILED;
	}

	memcpy(buffer, card(instance).blocks[lba].data(), blockSize);
	return HAL_SUCCESS;
}

bool cardWrite(void* instance, uint32_t lba, const uint8_t* buffer, uint32_t n) {
	EXPECT_EQ(n, 1u);
	card(instance).writes.push_back(lba);
	if (lba >= blockCount || (int)lba == card(instance).failWriteLba) {
		return HAL_FAILED;
	}

	memcpy(card(instance).blocks[lba].data(), buffer, blockSize);
	return HAL_SUCCESS;
}

bool cardGetInfo(void*, BlockDeviceInfo* info) {
	info->blk_size = blockSize;
	info->blk_num = blockCount;
	return HAL_SUCCESS;
}

bool cardSucceed(void*) {
	return HAL_SUCCESS;
}

const BaseBlockDeviceVMT cardVmt = {
		0,
		[](void* instance) { return card(instance).inserted; },
		[](void* instance) { return card(instance).writeProtected; },
		cardSucceed,
		cardSucceed,
		cardRead,
		cardWrite,
		cardSucceed,
		cardGetInfo,
};

FakeCard::FakeCard() {
	vmt = &cardVmt;
	state = BLK_READY;
	for (uint32_t i = 0; i < blockCount; i++) {
		blocks.push_back(originalBlock(i));
	}
}

// Behaves like the transport in mass_storage_device.cpp: a failed transfer moves 0 bytes
struct FakeUsb {
	std::vector<std::vector<uint8_t>> sentToPc;

	// How many blocks the PC has sent us in this command
	size_t receivedBlocks = 0;
	int transfers = 0;

	// USB goes away at this transfer (counting from 0), and every later transfer fails too
	int disconnectAtTransfer = never;
	// This transfer is cut short, but USB keeps working
	int shortAtTransfer = never;
	size_t shortLength = 31;

	bool connected() const {
		return disconnectAtTransfer == never || transfers <= disconnectAtTransfer;
	}
};

uint32_t usbTransmit(const SCSITransport* transport, const uint8_t* data, size_t len) {
	auto& usb = *static_cast<FakeUsb*>(transport->handler);
	usb.transfers++;
	if (!usb.connected()) {
		return 0;
	}

	usb.sentToPc.emplace_back(data, data + len);
	return len;
}

uint32_t usbReceive(const SCSITransport* transport, uint8_t* data, size_t len) {
	auto& usb = *static_cast<FakeUsb*>(transport->handler);
	const bool isShort = usb.transfers == usb.shortAtTransfer;
	usb.transfers++;
	if (!usb.connected()) {
		// data still has the previous block in it, just like the real thing
		return 0;
	}

	EXPECT_EQ(len, blockSize);
	auto block = sentBlock(usb.receivedBlocks++);
	const size_t received = isShort ? usb.shortLength : len;
	memcpy(data, block.data(), received);
	return received;
}

struct Sense {
	uint8_t key;
	uint8_t code;
	uint8_t qualifier;

	bool operator==(const Sense&) const = default;
};

void PrintTo(const Sense& s, std::ostream* os) {
	*os << "key " << (int)s.key << " code " << (int)s.code << " qualifier " << (int)s.qualifier;
}

constexpr Sense senseGood = {0x00, 0x00, 0x00};
constexpr Sense senseNoMedium = {0x02, 0x3A, 0x00};
constexpr Sense senseWriteError = {0x03, 0x0C, 0x00};
constexpr Sense senseReadError = {0x03, 0x11, 0x00};
constexpr Sense senseInvalidCommand = {0x05, 0x20, 0x00};
constexpr Sense senseOutOfRange = {0x05, 0x21, 0x00};
constexpr Sense senseAborted = {0x0B, 0x00, 0x00};

const scsi_inquiry_response_t inquiryResponse = {
		0x00, 0x80, 0x04, 0x02, 0x1F, 0x00, 0x00, 0x00, {'F', 'O', 'M', 'E'}, {'T', 'e', 's', 't'}, {'v', '1'}};
const scsi_unit_serial_number_inquiry_response_t serialResponse = {0x00, 0x80, 0x00, 0x08, {'1', '2', '3', '4'}};

class MassStorageScsi : public ::testing::Test {
protected:
	FakeCard sdCard;
	FakeUsb usb;

	void SetUp() override {
		m_transport.transmit = usbTransmit;
		m_transport.receive = usbReceive;
		m_transport.handler = &usb;

		m_config.transport = &m_transport;
		m_config.blkdev = &sdCard;
		m_config.blkbuf = m_buffer.data();
		m_config.inquiry_response = &inquiryResponse;
		m_config.unit_serial_number_inquiry_response = &serialResponse;

		m_buffer.fill(0xEE);
		scsiObjectInit(&m_target);
		scsiStart(&m_target, &m_config);
	}

	// Runs one command, on a USB connection that's working again if it wasn't before
	bool exec(std::array<uint8_t, 16> cmd) {
		usb.sentToPc.clear();
		usb.receivedBlocks = 0;
		usb.transfers = 0;
		return scsiExecCmd(&m_target, cmd.data()) == SCSI_SUCCESS;
	}

	bool readWrite(uint8_t opcode, uint32_t lba, uint16_t count) {
		return exec(
				{opcode,
				 0,
				 (uint8_t)(lba >> 24),
				 (uint8_t)(lba >> 16),
				 (uint8_t)(lba >> 8),
				 (uint8_t)lba,
				 0,
				 (uint8_t)(count >> 8),
				 (uint8_t)count});
	}

	bool read(uint32_t lba, uint16_t count) {
		return readWrite(SCSI_CMD_READ_10, lba, count);
	}

	bool write(uint32_t lba, uint16_t count) {
		return readWrite(SCSI_CMD_WRITE_10, lba, count);
	}

	uint32_t residue() const {
		return scsiResidue(&m_target);
	}

	// Asks for the sense data the way that the PC does, after USB has recovered
	Sense requestSense() {
		usb.disconnectAtTransfer = never;
		usb.shortAtTransfer = never;
		EXPECT_TRUE(exec({SCSI_CMD_REQUEST_SENSE, 0, 0, 0, 18}));
		if (usb.sentToPc.size() != 1 || usb.sentToPc[0].size() != 18) {
			ADD_FAILURE() << "wrong size of sense data";
			return {};
		}
		const auto& sense = usb.sentToPc[0];
		return {sense[2], sense[12], sense[13]};
	}

	// Checks that nothing on the card has changed, except count blocks from firstLba that hold what the PC sent
	void expectCardOnlyWritten(uint32_t firstLba, uint32_t count) {
		for (uint32_t i = 0; i < blockCount; i++) {
			const bool written = i >= firstLba && i < firstLba + count;
			EXPECT_EQ(sdCard.blocks[i], written ? sentBlock(i - firstLba) : originalBlock(i)) << "block " << i;
		}
	}

	void expectCardUntouched() {
		expectCardOnlyWritten(0, 0);
		EXPECT_THAT(sdCard.writes, IsEmpty());
	}

	// Checks that the PC got count whole blocks: the first few from the card, then zeros
	void expectPcReceived(uint32_t firstLba, size_t fromCard, size_t count) {
		ASSERT_EQ(usb.sentToPc.size(), count);
		for (size_t i = 0; i < count; i++) {
			const Block expected = i < fromCard ? originalBlock(firstLba + i) : filledBlock(0);
			EXPECT_EQ(usb.sentToPc[i], std::vector<uint8_t>(expected.begin(), expected.end())) << "transfer " << i;
		}
	}

private:
	SCSITransport m_transport;
	SCSITargetConfig m_config;
	SCSITarget m_target;
	Block m_buffer;
};
} // namespace

TEST_F(MassStorageScsi, ReadsBlocks) {
	EXPECT_TRUE(read(3, 4));

	expectPcReceived(3, 4, 4);
	EXPECT_THAT(sdCard.reads, ElementsAre(3, 4, 5, 6));
	EXPECT_EQ(residue(), 0u);
	EXPECT_EQ(requestSense(), senseGood);
	expectCardUntouched();
}

TEST_F(MassStorageScsi, WritesBlocks) {
	EXPECT_TRUE(write(3, 4));

	EXPECT_THAT(sdCard.writes, ElementsAre(3, 4, 5, 6));
	expectCardOnlyWritten(3, 4);
	EXPECT_EQ(residue(), 0u);
	EXPECT_EQ(requestSense(), senseGood);
}

TEST_F(MassStorageScsi, LastBlockIsInRange) {
	EXPECT_TRUE(read(blockCount - 1, 1));
	expectPcReceived(blockCount - 1, 1, 1);

	EXPECT_TRUE(write(blockCount - 1, 1));
	expectCardOnlyWritten(blockCount - 1, 1);
}

TEST_F(MassStorageScsi, ZeroBlocksIsNotAnError) {
	EXPECT_TRUE(read(3, 0));
	EXPECT_TRUE(write(3, 0));

	EXPECT_EQ(usb.transfers, 0);
	EXPECT_EQ(residue(), 0u);
	expectCardUntouched();
}

// This used to write the last block received over the rest of the blocks in the command
TEST_F(MassStorageScsi, WriteStopsWhenUsbDisconnects) {
	usb.disconnectAtTransfer = 2;
	EXPECT_FALSE(write(3, 6));

	// Only what was completely received got written, and it gave up straight away
	EXPECT_THAT(sdCard.writes, ElementsAre(3, 4));
	expectCardOnlyWritten(3, 2);
	EXPECT_EQ(usb.transfers, 3);
	EXPECT_EQ(residue(), 4 * blockSize);
	EXPECT_EQ(requestSense(), senseAborted);
}

TEST_F(MassStorageScsi, WriteStopsWhenUsbDisconnectsBeforeFirstBlock) {
	usb.disconnectAtTransfer = 0;
	EXPECT_FALSE(write(3, 6));

	expectCardUntouched();
	EXPECT_EQ(usb.transfers, 1);
	EXPECT_EQ(residue(), 6 * blockSize);
}

// For example the PC gave up on this command, and what arrived is the start of its next one
TEST_F(MassStorageScsi, ShortReceiveIsNotWritten) {
	usb.shortAtTransfer = 1;
	EXPECT_FALSE(write(3, 4));

	EXPECT_THAT(sdCard.writes, ElementsAre(3));
	expectCardOnlyWritten(3, 1);
	EXPECT_EQ(usb.transfers, 2);
	EXPECT_EQ(residue(), 3 * blockSize);
	EXPECT_EQ(requestSense(), senseAborted);
}

TEST_F(MassStorageScsi, AlmostCompleteReceiveIsNotWritten) {
	usb.shortAtTransfer = 0;
	usb.shortLength = blockSize - 1;
	EXPECT_FALSE(write(3, 1));

	expectCardUntouched();
	EXPECT_EQ(residue(), blockSize);
}

TEST_F(MassStorageScsi, ReadStopsWhenUsbDisconnects) {
	usb.disconnectAtTransfer = 2;
	EXPECT_FALSE(read(3, 6));

	EXPECT_THAT(sdCard.reads, ElementsAre(3, 4, 5));
	EXPECT_EQ(usb.transfers, 3);
	EXPECT_EQ(residue(), 4 * blockSize);
	EXPECT_EQ(requestSense(), senseAborted);
}

TEST_F(MassStorageScsi, CardReadFailureIsReported) {
	sdCard.failReadLba = 5;
	EXPECT_FALSE(read(3, 6));

	// The PC still gets all of the data it's waiting for, but not made up from old buffer contents
	expectPcReceived(3, 2, 6);
	// The card isn't used again after it fails
	EXPECT_THAT(sdCard.reads, ElementsAre(3, 4, 5));
	EXPECT_EQ(residue(), 4 * blockSize);
	EXPECT_EQ(requestSense(), senseReadError);
}

TEST_F(MassStorageScsi, CardWriteFailureIsReported) {
	sdCard.failWriteLba = 5;
	EXPECT_FALSE(write(3, 6));

	// The PC still gets to send all of its data
	EXPECT_EQ(usb.receivedBlocks, 6u);
	EXPECT_THAT(sdCard.writes, ElementsAre(3, 4, 5));
	expectCardOnlyWritten(3, 2);
	EXPECT_EQ(residue(), 4 * blockSize);
	EXPECT_EQ(requestSense(), senseWriteError);
}

TEST_F(MassStorageScsi, FailureOfLastBlockIsReported) {
	sdCard.failReadLba = 5;
	EXPECT_FALSE(read(3, 3));
	EXPECT_EQ(residue(), blockSize);
	EXPECT_EQ(requestSense(), senseReadError);

	sdCard.failWriteLba = 5;
	EXPECT_FALSE(write(3, 3));
	EXPECT_EQ(residue(), blockSize);
	EXPECT_EQ(requestSense(), senseWriteError);
}

TEST_F(MassStorageScsi, UsbDisconnectAfterCardFailureKeepsCardError) {
	sdCard.failWriteLba = 4;
	usb.disconnectAtTransfer = 3;
	EXPECT_FALSE(write(3, 6));

	EXPECT_THAT(sdCard.writes, ElementsAre(3, 4));
	expectCardOnlyWritten(3, 1);
	EXPECT_EQ(usb.transfers, 4);
	EXPECT_EQ(residue(), 5 * blockSize);
	EXPECT_EQ(requestSense(), senseWriteError);
}

TEST_F(MassStorageScsi, NextGoodCommandClearsError) {
	sdCard.failReadLba = 5;
	EXPECT_FALSE(read(3, 6));
	EXPECT_NE(residue(), 0u);

	EXPECT_TRUE(read(0, 2));
	expectPcReceived(0, 2, 2);
	EXPECT_EQ(residue(), 0u);
	EXPECT_EQ(requestSense(), senseGood);
}

// A failure that has nothing to do with data must not report what was left over from an earlier one
TEST_F(MassStorageScsi, ResidueIsNotLeftOverFromEarlierCommand) {
	usb.disconnectAtTransfer = 0;
	EXPECT_FALSE(exec({SCSI_CMD_INQUIRY, 0, 0, 0, 36}));
	EXPECT_EQ(residue(), sizeof(scsi_inquiry_response_t));

	usb.disconnectAtTransfer = never;
	EXPECT_FALSE(exec({0xFF}));
	EXPECT_EQ(residue(), 0u);
	EXPECT_EQ(requestSense(), senseInvalidCommand);
}

TEST_F(MassStorageScsi, ReadOutOfRange) {
	// Starts in range, but runs off the end
	EXPECT_FALSE(read(blockCount - 1, 2));

	EXPECT_THAT(sdCard.reads, IsEmpty());
	expectPcReceived(0, 0, 2);
	EXPECT_EQ(residue(), 2 * blockSize);
	EXPECT_EQ(requestSense(), senseOutOfRange);
}

TEST_F(MassStorageScsi, WriteOutOfRange) {
	EXPECT_FALSE(write(blockCount - 1, 2));

	expectCardUntouched();
	EXPECT_EQ(usb.receivedBlocks, 2u);
	EXPECT_EQ(residue(), 2 * blockSize);
	EXPECT_EQ(requestSense(), senseOutOfRange);
}

// The end of the request wraps around to block 1, so it looks like it's in range, and would write to block 0
TEST_F(MassStorageScsi, OutOfRangeAddressThatWraps) {
	EXPECT_FALSE(write(0xFFFFFFFF, 2));
	expectCardUntouched();
	EXPECT_EQ(requestSense(), senseOutOfRange);

	EXPECT_FALSE(read(0xFFFFFFFF, 2));
	EXPECT_THAT(sdCard.reads, IsEmpty());
	EXPECT_EQ(requestSense(), senseOutOfRange);
}

TEST_F(MassStorageScsi, Inquiry) {
	EXPECT_TRUE(exec({SCSI_CMD_INQUIRY, 0, 0, 0, 36}));
	ASSERT_EQ(usb.sentToPc.size(), 1u);
	ASSERT_EQ(usb.sentToPc[0].size(), sizeof(inquiryResponse));
	EXPECT_EQ(memcmp(usb.sentToPc[0].data(), &inquiryResponse, sizeof(inquiryResponse)), 0);

	// Serial number page
	EXPECT_TRUE(exec({SCSI_CMD_INQUIRY, 1, 0x80, 0, 12}));
	ASSERT_EQ(usb.sentToPc.size(), 1u);
	ASSERT_EQ(usb.sentToPc[0].size(), sizeof(serialResponse));
	EXPECT_EQ(memcmp(usb.sentToPc[0].data(), &serialResponse, sizeof(serialResponse)), 0);
}

TEST_F(MassStorageScsi, ReadCapacity) {
	EXPECT_TRUE(exec({SCSI_CMD_READ_CAPACITY_10}));
	ASSERT_EQ(usb.sentToPc.size(), 1u);
	// Last block, then block size, both big endian
	EXPECT_THAT(usb.sentToPc[0], ElementsAre(0, 0, 0, blockCount - 1, 0, 0, 2, 0));
}

TEST_F(MassStorageScsi, ReadFormatCapacities) {
	EXPECT_TRUE(exec({SCSI_CMD_READ_FORMAT_CAPACITIES, 0, 0, 0, 0, 0, 0, 0, 0xFC}));
	ASSERT_EQ(usb.sentToPc.size(), 1u);
	// Reserved bytes are zero, not whatever was on the stack
	EXPECT_THAT(usb.sentToPc[0], ElementsAre(0, 0, 0, 8, 0, 0, 0, blockCount, 2, 0, 2, 0));
}

TEST_F(MassStorageScsi, ModeSenseReportsWriteProtection) {
	EXPECT_TRUE(exec({SCSI_CMD_MODE_SENSE_6}));
	ASSERT_EQ(usb.sentToPc.size(), 1u);
	EXPECT_THAT(usb.sentToPc[0], ElementsAre(3, 0, 0, 0));

	sdCard.writeProtected = true;
	EXPECT_TRUE(exec({SCSI_CMD_MODE_SENSE_6}));
	ASSERT_EQ(usb.sentToPc.size(), 1u);
	EXPECT_THAT(usb.sentToPc[0], ElementsAre(3, 0, 0x80, 0));
}

TEST_F(MassStorageScsi, TestUnitReady) {
	EXPECT_TRUE(exec({SCSI_CMD_TEST_UNIT_READY}));

	sdCard.inserted = false;
	EXPECT_FALSE(exec({SCSI_CMD_TEST_UNIT_READY}));
	EXPECT_EQ(residue(), 0u);
	EXPECT_EQ(requestSense(), senseNoMedium);
}
