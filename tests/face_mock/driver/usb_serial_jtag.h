#pragma once
#include <string>
#include <cstring>
struct usb_serial_jtag_driver_config_t {
    unsigned rx_buffer_size, tx_buffer_size;
};
inline std::string incoming;
inline bool usb_serial_jtag_is_driver_installed() {
    return false;
}
inline int usb_serial_jtag_driver_install(usb_serial_jtag_driver_config_t *) {
    return 0;
}
inline int usb_serial_jtag_read_bytes(void *dest, unsigned n, int) {
    n = std::min(n, unsigned(incoming.size()));
    std::memcpy(dest, incoming.data(), n);
    incoming.erase(0, n);
    return int(n);
}
