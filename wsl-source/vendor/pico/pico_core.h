#ifndef EXPERIMENTAL_MZ2500_PICO_CORE_H
#define EXPERIMENTAL_MZ2500_PICO_CORE_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>
#include "midi_batch.h"
#include "device_control.h"

// PRIVATE PROTOTYPE: not a released Pico wire ABI or a Pico CPU emulator.
namespace mzpico {

constexpr std::size_t header_size = 12;
constexpr std::size_t max_frame_size = 4096;
constexpr std::size_t max_services = 8;
constexpr std::size_t max_jobs = 16;
constexpr std::size_t max_job_capacity = 32;
constexpr uint32_t capability_service_state = 0x00000100;
constexpr uint32_t capability_service_query = 0x00000400;
constexpr uint32_t capability_file_stream = 0x00000800;

enum class Command : uint8_t {
    Info = 1, Echo = 2, Services = 3, ServiceState = 4, DeviceControl = 5,
    Submit = 0x10, Poll = 0x11, Fetch = 0x12, Cancel = 0x13, ShortFloat = 0x20,
    MidiBatch = 0x21, MidiStatus = 0x22, MidiFlush = 0x23,
    FileStreamBegin = 0x30, FileStreamRead = 0x31, FileStreamStop = 0x32
};
enum class Result : uint8_t {
    Ok = 0, BadCommand, BadLength, StaleEpoch, NoService, DuplicateId,
    QueueFull, NoJob, Pending, AlreadyDone, NotCancelable, BadFrame,
    EpochExhausted, TimeRange, BusyMode, FileStreamEnd = 0x30, FileStreamError = 0x31, InProgress = 0xfe
};
enum class Fault : uint8_t {
    None = 0, Overflow, Underflow, WrongPhase, BadControl, ReadOnly,
    ClockReversed, EpochExhausted
};
enum class JobState : uint8_t { Pending = 0, Running = 1, Done = 2, CancelPending = 3 };
enum Status : uint8_t {
    TxReady = 1, RxReady = 2, XferBusy = 4, ResponsePending = 8,
    Error = 16, JobReady = 32
};
enum Control : uint8_t { Reset = 1, Ack = 2, ClearError = 4 };
constexpr uint16_t service_ok = 0;
constexpr uint16_t service_output_too_large = 0xff01;
constexpr uint16_t service_timed_out = 0xff02;

struct Header {
    uint32_t epoch = 0;
    uint32_t request_id = 0;
    uint16_t service = 0;
    uint16_t operation = 0;
};
struct Ticket {
    uint8_t device = 0;
    uint32_t epoch = 0;
    uint32_t request_id = 0;
    uint16_t service = 0;
    uint32_t continuation = 0; // Internal callback generation; never sent on the wire.
    bool operator==(const Ticket& other) const;
};
struct Request {
    Ticket ticket;
    uint16_t operation = 0;
    std::vector<uint8_t> payload;
    uint64_t accepted_us = 0; // Private VM timestamp, not part of the guest wire.
};
struct ServiceSpec {
    uint16_t id;
    uint16_t slot_capacity;
    bool diagnostic;
    uint64_t timeout_us; // Zero inherits Config::job_timeout_us.
    ServiceSpec(uint16_t id_, uint16_t slots_, bool diagnostic_ = true, uint64_t timeout_us_ = 0)
        : id(id_), slot_capacity(slots_), diagnostic(diagnostic_), timeout_us(timeout_us_) {}
};
struct Config {
    std::function<std::vector<uint8_t>(const std::vector<uint8_t>&)> device_control;
    // Read-only ServiceState op1 metadata. Empty means unsupported for service.
    std::function<std::vector<uint8_t>(uint16_t)> service_query;
    struct ShortReply { uint16_t status; std::vector<uint8_t> bytes; };
    // Only finite FLOAT3/5; presence also requires non-diagnostic service4650h.
    std::function<ShortReply(uint16_t, const std::vector<uint8_t>&)> short_float;
    bool float_wide = false; // Feature-off retains the original3/5 handler.
    bool file_stream = false; // One demand-driven 512B FILE stream, separate from ordinary jobs.
    bool service_state = false; // Opt-in read-only high-water query; no ID allocation.
    bool midi_batch = false;
    unsigned midi_fifo_capacity = 64;
    std::size_t frame_capacity = 256;
    std::size_t job_capacity = max_jobs; // Existing profiles retain their 16-job INFO contract.
    uint32_t epoch_seed = 1; // Caller must manage freshness across new process lifetimes.
    uint64_t transfer_delay_us = 0;
    uint64_t job_timeout_us = 0;
    bool hold_transfer = false; // Test-only fault injection.
    std::vector<ServiceSpec> services;
};

std::vector<uint8_t> encode(const Header& header, const std::vector<uint8_t>& payload);
bool decode(const std::vector<uint8_t>& bytes, Header& header);

class Core {
public:
    explicit Core(const Config& config, uint8_t device_index = 0);
    Core(const Core&) = delete;
    Core& operator=(const Core&) = delete;
    bool advance_to(uint64_t now_us);
    bool next_deadline(uint64_t& deadline_us) const;
    uint8_t read(uint8_t offset);
    void write(uint8_t offset, uint8_t value);
    bool reset();
    uint32_t epoch() const { return epoch_; }
    uint64_t now() const { return now_; }
    bool float_wide() const { return config_.float_wide; }
    MidiBatch* midi_batch() { return midi_batch_.get(); }
    std::size_t job_count(uint16_t service) const;
    bool state_transfer_pending(uint16_t service) const;
    // Single owner only: marshal backend callbacks here after advancing VM time.
    // Reset/timeout reject stale completion; they cannot undo external effects.
    bool take_pending(uint16_t service, Request& request);
    bool running(const Ticket& ticket) const;
    bool complete(const Ticket& ticket, uint16_t service_result,
                  const std::vector<uint8_t>& payload);

private:
    struct Service {
        uint16_t id;
        uint16_t slot_capacity;
        bool diagnostic;
        uint32_t last_id;
        uint64_t timeout_us;
    };
    struct Job {
        bool used = false;
        Ticket ticket;
        uint16_t operation = 0;
        JobState state = JobState::Pending;
        uint16_t result = service_ok;
        bool has_deadline = false;
        uint64_t deadline = 0;
        uint64_t accepted_us = 0;
        std::vector<uint8_t> input;
        std::vector<uint8_t> output;
    };
    struct FileStream {
        bool active=false, begun=false, need_backend=false, running=false, ready=false;
        bool cancelling=false, stopped=false, has_deadline=false;
        uint16_t phase=50, failure=0;
        uint32_t start=0,total=0,fetched=0,delivered=0;
        uint64_t deadline=0,accepted_us=0;
        Ticket ticket;
        std::vector<uint8_t> prefix,begin,data;
    } file_stream_;
    void execute_file_stream(Command command);
    bool complete_file_stream(const Ticket& key,uint16_t status,const std::vector<uint8_t>& payload);
    void arm_file_stream(uint16_t phase);
    std::vector<uint8_t> file_stream_terminal() const;
    enum class AckAction { None, Fetch, Cancel, FileData, FileEnd };
    Config config_;
    uint8_t device_index_;
    uint32_t epoch_;
    uint64_t now_ = 0;
    bool exhausted_ = false;
    Fault fault_ = Fault::None;
    Result result_ = Result::Ok;
    uint16_t tx_length_ = 0;
    std::vector<uint8_t> tx_;
    std::vector<uint8_t> frame_;
    std::vector<uint8_t> response_;
    std::size_t response_pos_ = 0;
    bool response_pending_ = false;
    bool transfer_busy_ = false;
    uint64_t transfer_deadline_ = 0;
    uint8_t command_ = 0;
    uint16_t frame_length_ = 0;
    AckAction ack_action_ = AckAction::None;
    Ticket ack_ticket_;
    std::vector<Service> services_;
    std::vector<Job> jobs_; // Bounded allocation once, when the profile is constructed.
    std::unique_ptr<MidiBatch> midi_batch_;

    void fault(Fault value);
    uint8_t status() const;
    void start(uint8_t command);
    void execute();
    void reply(Result result, const std::vector<uint8_t>& bytes);
    void ack();
    Service* service(uint16_t id);
    Job* job(const Ticket& ticket);
    bool can_collect() const;
    void expire_jobs(uint64_t time);
};

// Pure port router only. No DEVICE/Qt adapter or released emulator changes.
class Bus {
public:
    bool enable(std::size_t slot, const Config& config);
    void disable(std::size_t slot);
    bool advance_to(uint64_t now_us);
    uint8_t read_io8(uint32_t address, uint64_t now_us);
    void write_io8(uint32_t address, uint8_t value, uint64_t now_us);
    Core* device(std::size_t slot);
private:
    std::array<std::unique_ptr<Core>, 2> devices_;
    std::array<uint32_t, 2> last_epoch_{{0, 0}};
    uint64_t now_ = 0;
    Core* route(uint32_t address);
};
}
#endif
