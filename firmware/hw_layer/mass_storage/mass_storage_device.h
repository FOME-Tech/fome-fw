/**
 * @file	mass_storage_device.h
 *
 * @date April 9, 2021
 * @author Matthew Kennedy, (c) 2021
 *
 * This file implements a USB mass storage device with multiple LUNs, so multiple drives can be mounted at once.
 */

#include "lib_scsi/lib_scsi.h"
#include "thread_controller.h"

#if EFI_USB_MASS_STORAGE

// USB endpoint for mass storage data, in both directions
#define USB_MSD_DATA_EP 0x01

// The PC sends one of these for each command. See the USB Mass Storage Class Bulk-Only Transport specification.
struct __attribute__((packed)) msd_cbw_t {
	uint32_t signature;
	uint32_t tag;
	uint32_t data_len;
	uint8_t flags;
	uint8_t lun;
	uint8_t cmd_len;
	uint8_t cmd_data[16];
};
static_assert(sizeof(msd_cbw_t) == 31);

// And we send one of these at the end of each command
struct __attribute__((packed)) msd_csw_t {
	uint32_t signature;
	uint32_t tag;
	uint32_t data_residue;
	uint8_t status;
};
static_assert(sizeof(msd_csw_t) == 13);

// Tells the SCSI layer's transport functions where to send and receive
struct usb_scsi_transport_handler_t {
	USBDriver* usbp;
	usbep_t ep;
};

bool msd_request_hook_new(USBDriver* usbp);

class MassStorageController : public ThreadController<USB_MSD_THREAD_WA_SIZE> {
public:
	MassStorageController(USBDriver* usb);

	void attachLun(
			uint8_t lunIndex,
			BaseBlockDevice* blkdev,
			uint8_t* blkbuf,
			const scsi_inquiry_response_t* inquiry,
			const scsi_unit_serial_number_inquiry_response_t* serialInquiry);

protected:
	void ThreadTask() override;

private:
	static bool cbwValid(const msd_cbw_t& cbw, msg_t status);
	static bool cbwMeaningful(const msd_cbw_t& cbw);

	void sendCsw(uint8_t status, uint32_t residue);

	USBDriver* const m_usb;

	// temporary storage
	msd_cbw_t m_cbw;
	msd_csw_t m_csw;

	SCSITransport m_scsiTransport;
	usb_scsi_transport_handler_t m_scsiTransportHandler;

	chibios_rt::Mutex m_lunMutex;

	struct LunEntry {
		SCSITarget target;
		SCSITargetConfig config;
	};

	LunEntry m_luns[USB_MSD_LUN_COUNT];
};

#endif // EFI_USB_MASS_STORAGE
