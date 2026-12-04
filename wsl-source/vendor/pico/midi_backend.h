#ifndef MZ2500_EXPERIMENTAL_PICO_MIDI_BACKEND_H
#define MZ2500_EXPERIMENTAL_PICO_MIDI_BACKEND_H
#include "pico_core.h"
#include "midi_message.h"
#include <deque>
#ifndef _WIN32
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace mzpico {
// These are transport outcomes, never a WinMM or musical-completion ACK.
constexpr uint16_t midi_written = 0x0100;
constexpr uint16_t midi_disconnected = 0x8101;
constexpr uint16_t midi_full = 0x8102;
constexpr uint16_t midi_bad_message = 0x8103;
constexpr uint16_t midi_bad_operation = 0x8104;
constexpr uint16_t midi_transport_error = 0x8105;
struct MidiCompletion { Ticket ticket; uint16_t result; };

class MidiBackend {
public:
    static constexpr std::size_t capacity = 8;
    MidiBackend() = default;
    MidiBackend(const MidiBackend&) = delete;
    MidiBackend& operator=(const MidiBackend&) = delete;
    ~MidiBackend() { close(); }
    static bool valid(const std::vector<uint8_t>& bytes) {
        return valid_midi_message(bytes.data(), bytes.size());
    }
    bool open(unsigned port) {
        close();
#ifndef _WIN32
        if(port > 65535) return false;
        listen_ = ::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if(listen_ < 0) return false;
        // VM再構築直後も同じ待受ポートを再利用する（既存リスナーの共有はしない）。
        const int reuse = 1;
        if(::setsockopt(listen_, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse))) {
            close(); return false;
        }
        sockaddr_in a = {}; a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); a.sin_port = htons(uint16_t(port));
        if(::bind(listen_, reinterpret_cast<sockaddr*>(&a), sizeof(a)) || ::listen(listen_, 1)) {
            close(); return false;
        }
        socklen_t n = sizeof(a);
        if(::getsockname(listen_, reinterpret_cast<sockaddr*>(&a), &n)) { close(); return false; }
        port_ = ntohs(a.sin_port); return true;
#else
        (void)port; return false;
#endif
    }
    void reset_session() {
#ifndef _WIN32
        if(peer_ >= 0) ::close(peer_);
#endif
        peer_ = -1; queue_.clear(); done_.clear();
        // The bridge must reset/mute its sound device on EOF, before reconnecting.
    }
    void close() {
        reset_session();
#ifndef _WIN32
        if(listen_ >= 0) ::close(listen_);
#endif
        listen_ = -1; port_ = 0;
    }
    bool connected() const { return peer_ >= 0; }
    unsigned port() const { return port_; }
    // Batch owner supplies an already framed prefix; no job/completion is allocated.
    std::ptrdiff_t send_batch(const uint8_t* bytes,std::size_t length) {
#ifndef _WIN32
        if(peer_ < 0) return -1;
        const ssize_t n=::send(peer_,bytes,length,MSG_DONTWAIT | MSG_NOSIGNAL);
        if(n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return 0;
        if(n <= 0) { fail(); return -1; }
        return n;
#else
        (void)bytes; (void)length; return -1;
#endif
    }
    std::size_t pending() const { return queue_.size() + done_.size(); }
    bool enqueue(const Request& request, uint16_t& error) {
        if(request.operation != 1) { error = midi_bad_operation; return false; }
        if(!valid(request.payload)) { error = midi_bad_message; return false; }
        if(!connected()) { error = midi_disconnected; return false; }
        if(pending() >= capacity) { error = midi_full; return false; }
        Packet p; p.ticket = request.ticket;
        p.bytes.push_back(uint8_t(request.payload.size())); p.bytes.push_back(0);
        p.bytes.insert(p.bytes.end(), request.payload.begin(), request.payload.end());
        queue_.push_back(p); error = 0; return true;
    }
    void poll() {
#ifndef _WIN32
        if(listen_ < 0) return;
        // At most one accept, one peek and eight writes per VM callback; no retry loops.
        const int incoming = ::accept4(listen_, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if(incoming >= 0) {
            if(peer_ >= 0) ::close(incoming);
            else { peer_ = incoming; }
        }
        if(peer_ < 0) return;
        uint8_t byte;
        const ssize_t peek = ::recv(peer_, &byte, 1, MSG_PEEK | MSG_DONTWAIT);
        if(peek == 0 || peek > 0 || (peek < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
            fail(); return; // This draft protocol has no inbound ACK/data.
        }
        for(unsigned budget = 0; budget < 8 && !queue_.empty(); ++budget) {
            Packet& p = queue_.front();
            const ssize_t n = ::send(peer_, p.bytes.data() + p.sent, p.bytes.size() - p.sent,
                                     MSG_DONTWAIT | MSG_NOSIGNAL);
            if(n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return;
            if(n <= 0) { fail(); return; }
            p.sent += std::size_t(n);
            if(p.sent == p.bytes.size()) {
                done_.push_back(MidiCompletion{p.ticket, midi_written}); queue_.pop_front();
            }
        }
#endif
    }
    bool completion(MidiCompletion& out) {
        if(done_.empty()) return false;
        out = done_.front(); done_.pop_front(); return true;
    }
private:
    struct Packet { Ticket ticket; std::vector<uint8_t> bytes; std::size_t sent = 0; };
    int listen_ = -1, peer_ = -1;
    unsigned port_ = 0;
    std::deque<Packet> queue_;
    std::deque<MidiCompletion> done_;
    void fail() {
#ifndef _WIN32
        if(peer_ >= 0) ::close(peer_);
#endif
        peer_ = -1;
        while(!queue_.empty()) {
            done_.push_back(MidiCompletion{queue_.front().ticket, midi_transport_error}); queue_.pop_front();
        }
    }
};
}
#endif
