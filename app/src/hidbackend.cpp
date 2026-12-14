#include "hidbackend.h"
#include "nanokey_protocol.h"
#include <hidapi.h>
#ifdef __APPLE__
#include <hidapi_darwin.h>
#endif

class NativeHidBackend final : public HidBackend {
    hid_device *device = nullptr;
    bool initialized = false;
public:
    ~NativeHidBackend() override { close(); if (initialized) hid_exit(); }
    QVector<HidCandidate> enumerate() override {
        if (!initialized) {
            if (hid_init() != 0) return {};
            initialized = true;
#ifdef __APPLE__
            /* Shared access to the vendor collection; never seize the keyboard. */
            hid_darwin_set_open_exclusive(0);
#endif
        }
        QVector<HidCandidate> found;
        hid_device_info *list = hid_enumerate(NK_USB_VID, NK_USB_PID);
        for (auto *p = list; p; p = p->next) {
            if (p->usage_page != NK_USB_USAGE_PAGE || p->usage != NK_USB_USAGE ||
                (p->interface_number >= 0 && p->interface_number != NK_USB_INTERFACE)) continue;
            HidCandidate c{QByteArray(p->path), p->serial_number ?
                QString::fromWCharArray(p->serial_number) : QString()};
            bool duplicate = false;
            for (const auto &existing : found) if (existing.path == c.path) duplicate = true;
            if (!duplicate) found.push_back(c);
        }
        hid_free_enumeration(list);
        return found;
    }
    bool open(const QByteArray &path) override {
        close();
        device = hid_open_path(path.constData());
        return device != nullptr;
    }
    void close() override { if (device) hid_close(device); device = nullptr; }
    int write(const QByteArray &report) override {
        if (!device || report.size() != NK_REPORT_SIZE) return -1;
        /* HIDAPI requires a zero report-ID byte; it is not part of our wire frame. */
        QByteArray withId(1, '\0');
        withId += report;
        const int n = hid_write(device, reinterpret_cast<const unsigned char *>(withId.constData()),
                                static_cast<size_t>(withId.size()));
        return n == withId.size() ? static_cast<int>(NK_REPORT_SIZE) : -1;
    }
    int read(QByteArray &report) override {
        unsigned char bytes[NK_REPORT_SIZE + 1];
        int n = device ? hid_read_timeout(device, bytes, sizeof bytes, 0) : -1;
        if (n > 0) report = QByteArray(reinterpret_cast<const char *>(bytes), n);
        return n;
    }
    QString error() const override {
        const wchar_t *message = hid_error(device);
        return message ? QString::fromWCharArray(message) : QStringLiteral("USB HID access failed");
    }
};
std::unique_ptr<HidBackend> makeHidBackend() { return std::make_unique<NativeHidBackend>(); }
