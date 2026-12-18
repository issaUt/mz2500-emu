#pragma once

#include "devices/serial_sio.h"
#include <emscripten.h>

EM_JS(int, web_serial_connected, (), { return Module.serial?.connected() ? 1 : 0; });
EM_JS(unsigned, web_serial_generation, (), { return Module.serial?.generation() ?? 0; });
EM_JS(int, web_serial_receive, (), { return Module.serial?.receive() ?? -1; });
EM_JS(void, web_serial_send, (unsigned value), { Module.serial?.send(value); });
EM_JS(int, web_serial_writable, (), { return Module.serial?.writable() ? 1 : 0; });
EM_JS(unsigned, web_serial_signals, (), { return Module.serial?.signals() ?? 0; });
EM_JS(void, web_serial_clear, (), { Module.serial?.clearReceive(); });
EM_JS(int, web_serial_configure, (unsigned baud, unsigned bits, unsigned parity,
        unsigned stops, int flow, int rts, int dtr), {
    return Module.serial?.configure(baud, bits, parity, stops, flow, rts, dtr) ? 1 : 0;
});

struct WebSerialTransport {
    bool connected() const { return web_serial_connected() != 0; }
    unsigned generation() const { return web_serial_generation(); }
    int receive() { return web_serial_receive(); }
    void send(unsigned value) { web_serial_send(value); }
    bool writable() const { return web_serial_writable() != 0; }
    unsigned signals() const { return web_serial_signals(); }
    void clear_receive() { web_serial_clear(); }
    bool configure(unsigned baud, unsigned bits, unsigned parity, unsigned stops,
            bool flow, bool rts, bool dtr) {
        return web_serial_configure(baud, bits, parity, stops, flow, rts, dtr) != 0;
    }
};

using WebSerial = SerialSio<WebSerialTransport>;
