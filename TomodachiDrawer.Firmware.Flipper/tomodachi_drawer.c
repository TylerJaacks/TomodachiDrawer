#include <furi.h>
#include <furi_hal.h>
#include <gui/gui.h>
#include <storage/storage.h>
#include <dialogs/dialogs.h>

#define HID_EP_IN 0x81
#define HID_EP_OUT 0x01
#define HID_EP_SIZE 64
#define HID_INTERVAL 8

#define TDLD_VERSION 0x03

#define BTN_Y 0x0001
#define BTN_B 0x0002
#define BTN_A 0x0004
#define BTN_X 0x0008
#define BTN_L 0x0010
#define BTN_R 0x0020
#define BTN_ZL 0x0040
#define BTN_ZR 0x0080
#define BTN_MINUS 0x0101
#define BTN_PLUS 0x0102
#define BTN_LCLICK 0x0104
#define BTN_RCLICK 0x0108
#define BTN_HOME 0x0110
#define BTN_CAPTURE 0x0120

#define DPAD_NEUTRAL 8
#define STICK_CENTER 128

#define OPCODE_PRESS_BUTTON 0x1
#define OPCODE_RELEASE_BUTTON 0x2
#define OPCODE_PRESS_DPAD 0x3
#define OPCODE_RELEASE_DPAD 0x4
#define OPCODE_RELEASE_ALL 0x5
#define OPCODE_DELAY 0x6
#define OPCODE_SET_STICK 0x7
#define OPCODE_TAP_BUTTON 0x8
#define OPCODE_TAP_DPAD 0x9
#define OPCODE_INVALID 0x0
#define OPCODE_REPEAT_LAST_1 0xE
#define OPCODE_REPEAT_LAST_2 0xF

typedef enum {
    AppEventInput,
} AppEventType;

typedef struct {
    AppEventType type;
    InputEvent input;
} AppEvent;

typedef struct {
    ViewPort* view_port;
    FuriMessageQueue* event_queue;
    FuriSemaphore* hid_semaphore;
    uint8_t report[8];
    bool connected;
    volatile bool abort_requested;
} App;

static const uint16_t button_map[] = {
    BTN_A,
    BTN_B,
    BTN_X,
    BTN_Y,
    BTN_L,
    BTN_R,
    BTN_ZL,
    BTN_ZR,
    BTN_MINUS,
    BTN_PLUS,
    BTN_LCLICK,
    BTN_RCLICK,
    BTN_HOME,
    BTN_CAPTURE,
};

static const uint8_t hid_report_desc[] = {
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0x15, 0x00,
    0x25, 0x01, 0x35, 0x00, 0x45, 0x01, 0x75, 0x01,
    0x95, 0x10, 0x05, 0x09, 0x19, 0x01, 0x29, 0x10,
    0x81, 0x02, 0x05, 0x01, 0x25, 0x07, 0x46, 0x3B,
    0x01, 0x75, 0x04, 0x95, 0x01, 0x65, 0x14, 0x09,
    0x39, 0x81, 0x42, 0x65, 0x00, 0x95, 0x01, 0x81,
    0x01, 0x26, 0xFF, 0x00, 0x46, 0xFF, 0x00, 0x09,
    0x30, 0x09, 0x31, 0x09, 0x32, 0x09, 0x35, 0x75,
    0x08, 0x95, 0x04, 0x81, 0x02, 0xC0,
};

struct GamepadIntfDescriptor {
    struct usb_interface_descriptor hid;
    struct usb_hid_descriptor hid_desc;
    struct usb_endpoint_descriptor hid_ep_in;
} FURI_PACKED;

struct GamepadConfigDescriptor {
    struct usb_config_descriptor config;
    struct GamepadIntfDescriptor intf;
} FURI_PACKED;

static struct usb_device_descriptor gamepad_device_desc = {
    .bLength = sizeof(struct usb_device_descriptor),
    .bDescriptorType = USB_DTYPE_DEVICE,
    .bcdUSB = VERSION_BCD(2, 0),
    .bDeviceClass = USB_CLASS_PER_INTERFACE,
    .bDeviceSubClass = USB_SUBCLASS_NONE,
    .bDeviceProtocol = USB_PROTO_NONE,
    .bMaxPacketSize0 = USB_EP0_SIZE,
    .idVendor = 0x0F0D,
    .idProduct = 0x0092,
    .bcdDevice = VERSION_BCD(1, 0),
    .iManufacturer = 1,
    .iProduct = 2,
    .iSerialNumber = 0,
    .bNumConfigurations = 1,
};

static const struct GamepadConfigDescriptor gamepad_config_desc = {
    .config =
        {
            .bLength = sizeof(struct usb_config_descriptor),
            .bDescriptorType = USB_DTYPE_CONFIGURATION,
            .wTotalLength = sizeof(struct GamepadConfigDescriptor),
            .bNumInterfaces = 1,
            .bConfigurationValue = 1,
            .iConfiguration = NO_DESCRIPTOR,
            .bmAttributes = USB_CFG_ATTR_RESERVED | USB_CFG_ATTR_SELFPOWERED,
            .bMaxPower = USB_CFG_POWER_MA(500),
        },
    .intf =
        {
            .hid =
                {
                    .bLength = sizeof(struct usb_interface_descriptor),
                    .bDescriptorType = USB_DTYPE_INTERFACE,
                    .bInterfaceNumber = 0,
                    .bAlternateSetting = 0,
                    .bNumEndpoints = 1,
                    .bInterfaceClass = USB_CLASS_HID,
                    .bInterfaceSubClass = USB_HID_SUBCLASS_NONBOOT,
                    .bInterfaceProtocol = USB_HID_PROTO_NONBOOT,
                    .iInterface = NO_DESCRIPTOR,
                },
            .hid_desc =
                {
                    .bLength = sizeof(struct usb_hid_descriptor),
                    .bDescriptorType = USB_DTYPE_HID,
                    .bcdHID = VERSION_BCD(1, 11),
                    .bCountryCode = USB_HID_COUNTRY_NONE,
                    .bNumDescriptors = 1,
                    .bDescriptorType0 = USB_DTYPE_HID_REPORT,
                    .wDescriptorLength0 = sizeof(hid_report_desc),
                },
            .hid_ep_in =
                {
                    .bLength = sizeof(struct usb_endpoint_descriptor),
                    .bDescriptorType = USB_DTYPE_ENDPOINT,
                    .bEndpointAddress = HID_EP_IN,
                    .bmAttributes = USB_EPTYPE_INTERRUPT,
                    .wMaxPacketSize = HID_EP_SIZE,
                    .bInterval = HID_INTERVAL,
                },
        },
};

static usbd_device* usb_dev;
static App* active_app;
static void* manufacturer_string;
static void* product_string;

static void* make_string_descriptor(const char* str) {
    size_t len = strlen(str);
    struct usb_string_descriptor* desc = malloc(len * 2 + 2);
    desc->bLength = len * 2 + 2;
    desc->bDescriptorType = USB_DTYPE_STRING;
    for(size_t i = 0; i < len; i++) desc->wString[i] = str[i];
    return desc;
}

static usbd_respond gamepad_ep_config(usbd_device* dev, uint8_t cfg) {
    if(cfg == 0) {
        usbd_ep_deconfig(dev, HID_EP_IN);
        usbd_reg_endpoint(dev, HID_EP_IN, NULL);
        return usbd_ack;
    }
    if(cfg != 1) return usbd_fail;
    usbd_ep_config(dev, HID_EP_IN, USB_EPTYPE_INTERRUPT, HID_EP_SIZE);
    usbd_reg_endpoint(dev, HID_EP_IN, hid_callback);
    usbd_ep_write(dev, HID_EP_IN, 0, 0);
    return usbd_ack;
}

static usbd_respond gamepad_control(
    usbd_device* dev,
    usbd_ctlreq* req,
    usbd_rqc_callback* callback) {
    UNUSED(callback);
    if(((USB_REQ_RECIPIENT | USB_REQ_TYPE) & req->bmRequestType) ==
           (USB_REQ_INTERFACE | USB_REQ_STANDARD) &&
       req->wIndex == 0 && req->bRequest == USB_STD_GET_DESCRIPTOR) {
        switch(req->wValue >> 8) {
        case USB_DTYPE_HID:
            dev->status.data_ptr = (uint8_t*)&gamepad_config_desc.intf.hid_desc;
            dev->status.data_count = sizeof(gamepad_config_desc.intf.hid_desc);
            return usbd_ack;
        case USB_DTYPE_HID_REPORT:
            dev->status.data_ptr = (uint8_t*)hid_report_desc;
            dev->status.data_count = sizeof(hid_report_desc);
            return usbd_ack;
        default:
            return usbd_fail;
        }
    }
    if(((USB_REQ_RECIPIENT | USB_REQ_TYPE) & req->bmRequestType) ==
           (USB_REQ_INTERFACE | USB_REQ_CLASS) &&
       req->wIndex == 0) {
        switch(req->bRequest) {
        case USB_HID_SETIDLE:
            return usbd_ack;
        default:
            return usbd_fail;
        }
    }
    return usbd_fail;
}

static void gamepad_init(usbd_device* dev, FuriHalUsbInterface* intf, void* ctx) {
    UNUSED(intf);
    UNUSED(ctx);
    usb_dev = dev;
    usbd_reg_config(dev, gamepad_ep_config);
    usbd_reg_control(dev, gamepad_control);
    usbd_connect(dev, true);
}

static void gamepad_deinit(usbd_device* dev) {
    usbd_reg_config(dev, NULL);
    usbd_reg_control(dev, NULL);
    free(manufacturer_string);
    free(product_string);
    manufacturer_string = NULL;
    product_string = NULL;
}

static void gamepad_wakeup(usbd_device* dev) {
    UNUSED(dev);
    if(active_app) active_app->connected = true;
}

static void gamepad_suspend(usbd_device* dev) {
    UNUSED(dev);
    if(active_app) active_app->connected = false;
}

static FuriHalUsbInterface gamepad_usb_interface = {
    .init = gamepad_init,
    .deinit = gamepad_deinit,
    .wakeup = gamepad_wakeup,
    .suspend = gamepad_suspend,
    .dev_descr = &gamepad_device_desc,
    .str_manuf_descr = NULL,
    .str_prod_descr = NULL,
    .str_serial_descr = NULL,
    .cfg_descr = (void*)&gamepad_config_desc,
};

static void hid_press(App* app, uint16_t btn) {
    app->report[btn >> 8] |= (btn & 0xff);
}

static void hid_release(App* app, uint16_t btn) {
    app->report[btn >> 8] &= ~(btn & 0xff);
}

static void hid_release_all(App* app) {
    memset(app->report, 0, 8);
    app->report[2] = DPAD_NEUTRAL;
    app->report[3] = STICK_CENTER;
    app->report[4] = STICK_CENTER;
    app->report[5] = STICK_CENTER;
    app->report[6] = STICK_CENTER;
}

static bool hid_send(App* app) {
    if(!app->connected) return false;
    if(furi_semaphore_acquire(app->hid_semaphore, 16) != FuriStatusOk) return false;
    usbd_ep_write(usb_dev, HID_EP_IN, app->report, 8);
    return true;
}

static void hid_callback(usbd_device* dev, uint8_t event, uint8_t ep) {
    UNUSED(dev);
    UNUSED(ep);
    if(event == usbd_evt_eptx && active_app) {
        furi_semaphore_release(active_app->hid_semaphore);
    }
}

static bool delay_ms(App* app, uint32_t ms) {
    for(uint32_t i = 0; i < ms && !app->abort_requested; i++) {
        hid_send(app);
        furi_delay_ms(1);
    }
    return !app->abort_requested;
}

static void app_render_callback(Canvas* canvas, void* ctx) {
    App* app = ctx;
    canvas_clear(canvas);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 2, 10, "Tomodachi Drawer");
    canvas_set_font(canvas, FontSecondary);
    canvas_draw_str(canvas, 2, 28, app->connected ? "USB: Connected" : "USB: Waiting");
    canvas_draw_str(canvas, 2, 43, app->abort_requested ? "Playback aborted" : "Hold Back to stop");
    canvas_draw_str(canvas, 2, 62, "Pokken / HORI 0F0D:0092");
}

static void app_input_callback(InputEvent* event, void* ctx) {
    AppEvent app_event = {.type = AppEventInput, .input = *event};
    furi_message_queue_put(ctx, &app_event, FuriWaitForever);
}

static bool run_plain_record(App* app, Storage* storage, File* file, uint8_t record) {
    UNUSED(storage);
    uint8_t opcode = record >> 4;
    uint8_t nibble = record & 0x0F;

    switch(opcode) {
    case OPCODE_PRESS_BUTTON:
        if(nibble < COUNT_OF(button_map)) {
            hid_press(app, button_map[nibble]);
            hid_send(app);
        }
        break;
    case OPCODE_RELEASE_BUTTON:
        if(nibble < COUNT_OF(button_map)) {
            hid_release(app, button_map[nibble]);
            hid_send(app);
        }
        break;
    case OPCODE_PRESS_DPAD:
        app->report[2] = nibble;
        hid_send(app);
        break;
    case OPCODE_RELEASE_DPAD:
        app->report[2] = DPAD_NEUTRAL;
        hid_send(app);
        break;
    case OPCODE_RELEASE_ALL:
        hid_release_all(app);
        hid_send(app);
        break;
    case OPCODE_DELAY: {
        uint8_t low;
        if(storage_file_read(file, &low, 1) != 1) return false;
        uint32_t ms = ((nibble << 8) | low);
        if(!delay_ms(app, ms)) return false;
        break;
    }
    case OPCODE_SET_STICK: {
        uint8_t value;
        if(storage_file_read(file, &value, 1) != 1) return false;
        if(nibble <= 3) app->report[3 + nibble] = value;
        hid_send(app);
        break;
    }
    case OPCODE_TAP_BUTTON:
        if(nibble < COUNT_OF(button_map)) {
            hid_press(app, button_map[nibble]);
            hid_send(app);
            delay_ms(app, 25);
            hid_release(app, button_map[nibble]);
            hid_send(app);
            delay_ms(app, 25);
        }
        break;
    case OPCODE_TAP_DPAD:
        app->report[2] = nibble;
        hid_send(app);
        delay_ms(app, 25);
        app->report[2] = DPAD_NEUTRAL;
        hid_send(app);
        delay_ms(app, 25);
        break;
    case OPCODE_INVALID:
        return false;
    default:
        break;
    }
    return true;
}

static bool playback(App* app, Storage* storage, File* file) {
    uint8_t last_record = 0;
    bool has_last_record = false;

    hid_release_all(app);
    hid_send(app);

    while(!app->abort_requested) {
        AppEvent event;
        if(furi_message_queue_get(app->event_queue, &event, 1) == FuriStatusOk) {
            if(event.type == AppEventInput &&
               event.input.key == InputKeyBack &&
               (event.input.type == InputTypePress || event.input.type == InputTypeRepeat)) {
                app->abort_requested = true;
                break;
            }
        }

        view_port_update(app->view_port);

        uint8_t record;
        if(storage_file_read(file, &record, 1) != 1) break;

        uint8_t opcode = record >> 4;
        uint8_t nibble = record & 0x0F;
        if(opcode == OPCODE_INVALID) break;

        if(opcode == OPCODE_REPEAT_LAST_1) {
            if(!has_last_record) continue;
            for(uint8_t i = 0; i < nibble && !app->abort_requested; i++) {
                if(!run_plain_record(app, storage, file, last_record)) break;
            }
            continue;
        }

        if(opcode == OPCODE_REPEAT_LAST_2) {
            if(!has_last_record) {
                uint8_t low;
                if(storage_file_read(file, &low, 1) != 1) break;
                continue;
            }
            uint8_t low;
            if(storage_file_read(file, &low, 1) != 1) break;
            uint16_t repeats = ((nibble << 8) | low);
            for(uint16_t i = 0; i < repeats && !app->abort_requested; i++) {
                if(!run_plain_record(app, storage, file, last_record)) break;
            }
            continue;
        }

        if(!run_plain_record(app, storage, file, record)) break;

        if(opcode == OPCODE_DELAY || opcode == OPCODE_SET_STICK) {
            has_last_record = false;
        } else {
            last_record = record;
            has_last_record = true;
        }
    }

    hid_release_all(app);
    hid_send(app);
    return app->abort_requested;
}

int32_t tomodachi_drawer_app(void* p) {
    UNUSED(p);

    DialogsApp* dialogs = furi_record_open(RECORD_DIALOGS);
    FuriString* file_path = furi_string_alloc_set("/ext/apps_data/tomodachi_drawer");
    DialogsFileBrowserOptions browser_options;
    dialog_file_browser_set_basic_options(&browser_options, "tdld", NULL);
    browser_options.base_path = "/ext/apps_data/tomodachi_drawer";
    browser_options.skip_assets = true;

    bool selected = dialog_file_browser_show(
        dialogs, file_path, file_path, &browser_options);

    if(!selected) {
        furi_record_close(RECORD_DIALOGS);
        furi_string_free(file_path);
        return 0;
    }

    Storage* storage = furi_record_open(RECORD_STORAGE);
    File* file = storage_file_alloc(storage);
    bool valid = false;
    if(storage_file_open(file, furi_string_get_cstr(file_path), FSAM_READ, FSOM_OPEN_EXISTING)) {
        uint8_t header[6];
        if(storage_file_read(file, header, sizeof(header)) == sizeof(header) &&
           header[0] == 'T' && header[1] == 'D' &&
           header[2] == 'L' && header[3] == 'D' &&
           header[4] == TDLD_VERSION && header[5] == 0) {
            valid = true;
        }
    }

    if(!valid) {
        storage_file_close(file);
        storage_file_free(file);
        furi_record_close(RECORD_STORAGE);
        furi_string_free(file_path);
        dialog_message_show_storage_error(dialogs, "Invalid TDLD file");
        furi_record_close(RECORD_DIALOGS);
        return 0;
    }
    furi_record_close(RECORD_DIALOGS);

    App* app = malloc(sizeof(App));
    memset(app, 0, sizeof(App));
    app->event_queue = furi_message_queue_alloc(8, sizeof(AppEvent));
    app->view_port = view_port_alloc();
    app->hid_semaphore = furi_semaphore_alloc(1, 1);
    hid_release_all(app);
    app->connected = false;

    view_port_draw_callback_set(app->view_port, app_render_callback, app);
    view_port_input_callback_set(app->view_port, app_input_callback, app->event_queue);

    Gui* gui = furi_record_open(RECORD_GUI);
    gui_add_view_port(gui, app->view_port, GuiLayerFullscreen);
    active_app = app;

    manufacturer_string = make_string_descriptor("HORI CO., LTD.");
    product_string = make_string_descriptor("POKKEN CONTROLLER");
    gamepad_usb_interface.str_manuf_descr = manufacturer_string;
    gamepad_usb_interface.str_prod_descr = product_string;
    gamepad_device_desc.iManufacturer = 1;
    gamepad_device_desc.iProduct = 2;

    FuriHalUsbInterface* previous_interface = furi_hal_usb_get_config();
    furi_hal_usb_unlock();
    if(!furi_hal_usb_set_config(&gamepad_usb_interface, NULL)) {
        app->abort_requested = true;
    }

    playback(app, storage, file);

    furi_hal_usb_set_config(previous_interface, NULL);
    furi_hal_usb_unlock();

    gui_remove_view_port(gui, app->view_port);
    furi_record_close(RECORD_GUI);
    view_port_free(app->view_port);
    furi_semaphore_free(app->hid_semaphore);
    furi_message_queue_free(app->event_queue);
    active_app = NULL;

    storage_file_close(file);
    storage_file_free(file);
    furi_record_close(RECORD_STORAGE);
    furi_string_free(file_path);
    free(app);

    return 0;
}
