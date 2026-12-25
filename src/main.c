#include <sample_usbd.h>

#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>
#include <zephyr/usb/class/hid.h>
#include <zephyr/usb/class/usbd_hid.h>
#include <zephyr/usb/usbd.h>

LOG_MODULE_REGISTER(usb_mock, LOG_LEVEL_INF);

#define KEYBOARD_REPORT_SIZE 8
#define KEYBOARD_KEY_OFFSET 2
#define MOUSE_REPORT_SIZE 4
#define MOUSE_X_OFFSET 1

static const uint8_t keyboard_report_desc[] = HID_KEYBOARD_REPORT_DESC();
static const uint8_t mouse_report_desc[] = HID_MOUSE_REPORT_DESC(2);
UDC_STATIC_BUF_DEFINE(keyboard_report, KEYBOARD_REPORT_SIZE);
UDC_STATIC_BUF_DEFINE(mouse_report, MOUSE_REPORT_SIZE);
K_SEM_DEFINE(keyboard_interface_ready, 0, 1);
K_SEM_DEFINE(mouse_interface_ready, 0, 1);
static uint32_t keyboard_idle_duration_ms;
static uint32_t mouse_idle_duration_ms;

static void keyboard_iface_ready(const struct device *dev, bool ready)
{
	LOG_INF("HID keyboard interface %s", ready ? "ready" : "not ready");
	if (ready) {
		k_sem_give(&keyboard_interface_ready);
	}
}

static int keyboard_get_report(const struct device *dev, uint8_t type,
			       uint8_t id, uint16_t len, uint8_t *buf)
{
	if (type != HID_REPORT_TYPE_INPUT || id != 0) {
		return -ENOTSUP;
	}

	len = MIN(len, KEYBOARD_REPORT_SIZE);
	memcpy(buf, keyboard_report, len);
	return len;
}

static void keyboard_set_protocol(const struct device *dev, uint8_t protocol)
{
	LOG_INF("HID protocol: %s", protocol == HID_PROTOCOL_BOOT ? "boot" : "report");
}

static void keyboard_set_idle(const struct device *dev, uint8_t id,
			      uint32_t duration_ms)
{
	if (id == 0) {
		keyboard_idle_duration_ms = duration_ms;
	}
}

static void mouse_iface_ready(const struct device *dev, bool ready)
{
	LOG_INF("HID mouse interface %s", ready ? "ready" : "not ready");
	if (ready) {
		k_sem_give(&mouse_interface_ready);
	}
}

static int mouse_get_report(const struct device *dev, uint8_t type,
			    uint8_t id, uint16_t len, uint8_t *buf)
{
	if (type != HID_REPORT_TYPE_INPUT || id != 0) {
		return -ENOTSUP;
	}

	len = MIN(len, MOUSE_REPORT_SIZE);
	memcpy(buf, mouse_report, len);
	return len;
}

static void mouse_set_protocol(const struct device *dev, uint8_t protocol)
{
	LOG_INF("Mouse HID protocol: %s",
		protocol == HID_PROTOCOL_BOOT ? "boot" : "report");
}

static void mouse_set_idle(const struct device *dev, uint8_t id,
			   uint32_t duration_ms)
{
	if (id == 0) {
		mouse_idle_duration_ms = duration_ms;
	}
}

static const struct hid_device_ops keyboard_ops = {
	.iface_ready = keyboard_iface_ready,
	.get_report = keyboard_get_report,
	.set_protocol = keyboard_set_protocol,
	.set_idle = keyboard_set_idle,
};

static const struct hid_device_ops mouse_ops = {
	.iface_ready = mouse_iface_ready,
	.get_report = mouse_get_report,
	.set_protocol = mouse_set_protocol,
	.set_idle = mouse_set_idle,
};

static void usb_message_cb(struct usbd_context *const usbd_ctx,
			   const struct usbd_msg *const msg)
{
	LOG_INF("USB device event: %s", usbd_msg_type_string(msg->type));

	if (usbd_can_detect_vbus(usbd_ctx)) {
		if (msg->type == USBD_MSG_VBUS_READY) {
			if (usbd_enable(usbd_ctx) != 0) {
				LOG_ERR("Could not enable USB device");
			}
		} else if (msg->type == USBD_MSG_VBUS_REMOVED) {
			if (usbd_disable(usbd_ctx) != 0) {
				LOG_ERR("Could not disable USB device");
			}
		}
	}
}

static int send_key_report(const struct device *hid_dev, uint8_t key)
{
	int ret;

	keyboard_report[KEYBOARD_KEY_OFFSET] = key;
	ret = hid_device_submit_report(hid_dev, KEYBOARD_REPORT_SIZE,
				       keyboard_report);
	if (ret != 0) {
		return ret;
	}

	k_sleep(K_MSEC(100));
	keyboard_report[KEYBOARD_KEY_OFFSET] = 0;
	return hid_device_submit_report(hid_dev, KEYBOARD_REPORT_SIZE,
					keyboard_report);
}

static int send_mouse_move(const struct device *hid_dev, int8_t x)
{
	int ret;

	mouse_report[MOUSE_X_OFFSET] = (uint8_t)x;
	ret = hid_device_submit_report(hid_dev, MOUSE_REPORT_SIZE, mouse_report);
	if (ret != 0) {
		return ret;
	}

	k_sleep(K_MSEC(50));
	mouse_report[MOUSE_X_OFFSET] = 0;
	return hid_device_submit_report(hid_dev, MOUSE_REPORT_SIZE, mouse_report);
}

int main(void)
{
	struct usbd_context *usb;
	const struct device *keyboard_dev;
	const struct device *mouse_dev;
	int ret;

	keyboard_dev = DEVICE_DT_GET(DT_NODELABEL(hid_keyboard));
	mouse_dev = DEVICE_DT_GET(DT_NODELABEL(hid_mouse));
	if (!device_is_ready(keyboard_dev) || !device_is_ready(mouse_dev)) {
		LOG_ERR("Keyboard or mouse HID device is not ready");
		return -ENODEV;
	}

	ret = hid_device_register(keyboard_dev, keyboard_report_desc,
				  sizeof(keyboard_report_desc), &keyboard_ops);
	if (ret != 0) {
		LOG_ERR("Could not register HID keyboard: %d", ret);
		return ret;
	}

	ret = hid_device_register(mouse_dev, mouse_report_desc,
				  sizeof(mouse_report_desc), &mouse_ops);
	if (ret != 0) {
		LOG_ERR("Could not register HID mouse: %d", ret);
		return ret;
	}

	usb = sample_usbd_init_device(usb_message_cb);
	if (usb == NULL) {
		LOG_ERR("Could not initialize USB device stack");
		return -ENODEV;
	}

	if (!usbd_can_detect_vbus(usb)) {
		ret = usbd_enable(usb);
		if (ret != 0) {
			LOG_ERR("Could not enable USB device: %d", ret);
			return ret;
		}
	}

	LOG_INF("USB HID keyboard and mouse test started");
	LOG_INF("After enumeration, sending one 'a' and a small mouse move");

	k_sem_take(&keyboard_interface_ready, K_FOREVER);
	k_sem_take(&mouse_interface_ready, K_FOREVER);
	ret = send_key_report(keyboard_dev, HID_KEY_A);
	if (ret != 0) {
		LOG_ERR("Could not send keyboard report: %d", ret);
		return ret;
	}

	LOG_INF("Test keypress sent");
	ret = send_mouse_move(mouse_dev, 5);
	if (ret != 0) {
		LOG_ERR("Could not send mouse report: %d", ret);
		return ret;
	}

	LOG_INF("Test mouse movement sent");
	return 0;
}
