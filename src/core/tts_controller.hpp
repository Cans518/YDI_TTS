#pragma once

#include "core/preferences.hpp"
#include "core/serial_transaction.hpp"

namespace ydi {

struct PortInfo {
    std::string name;
    std::string description;
    [[nodiscard]] bool valid() const;
    bool operator==(const PortInfo&) const = default;
};

enum class Operation { None, Speech, Test, Volume, Speed, Sound, ReadConfiguration };
enum class NoticeTone { Info, Busy, Success, Error };
enum class ParameterBadge { None, Applied, Read };

struct ParameterLevel {
    int pending = 0;
    std::optional<int> confirmed_level;
    ParameterBadge badge = ParameterBadge::None;

    [[nodiscard]] ParameterBadge visible_badge() const
    {
        return confirmed_level == pending ? badge : ParameterBadge::None;
    }
};

struct SoundSelection {
    int voice_id = Configuration{}.voice_id;
    int pitch_level = 3;
    bool operator==(const SoundSelection&) const = default;
};

struct SpeechWait {
    int budget_ms;
    Milliseconds elapsed_ms;
    [[nodiscard]] std::string detail() const;
};

struct UiState {
    static constexpr auto InitialNotice = "打开串口即可播报 · 回车快捷发送";

    std::vector<PortInfo> ports;
    std::string selected_port;
    std::string connected_port;
    std::string hotplug_notice;
    std::optional<Milliseconds> last_module_response_ms;
    std::uint64_t focus_text_request = 0;

    std::string text;
    TextError text_error = TextError::Empty;
    std::size_t encoded_bytes = 0;
    NoticeTone tone = NoticeTone::Info;
    std::string notice = InitialNotice;
    bool validation_notice = false;
    Operation operation = Operation::None;
    std::optional<SpeechWait> speech_wait;

    Configuration confirmed;
    std::optional<Configuration> submitted;
    ParameterLevel volume;
    ParameterLevel speed;
    SoundSelection pending_sound;
    UiPreferences preferences;

    [[nodiscard]] bool connected() const { return !connected_port.empty(); }
    [[nodiscard]] bool busy() const { return operation != Operation::None; }
    [[nodiscard]] bool can_open() const { return !connected() && !selected_port.empty(); }
    [[nodiscard]] bool can_operate() const { return connected() && !busy(); }
    [[nodiscard]] bool can_send() const { return can_operate() && text_error == TextError::None; }
    [[nodiscard]] std::string_view send_label() const;
    [[nodiscard]] std::string byte_count_label() const;
    [[nodiscard]] std::string_view connection_detail() const;
};

class TtsController {
public:
    // All methods and transport notifications run on the scheduler's event loop.
    using StateChanged = std::function<void(UiState)>;
    // An empty optional indicates that the scan failed.
    using PortEnumerator = std::function<std::optional<std::vector<PortInfo>>(bool include_bluetooth)>;
    TtsController(std::shared_ptr<ISerialTransport> transport, IScheduler& scheduler,
                  UiPreferences preferences = {}, StateChanged changed = {}, PortEnumerator enumerate_ports = {});
    ~TtsController();
    TtsController(const TtsController&) = delete;
    TtsController& operator=(const TtsController&) = delete;

    [[nodiscard]] UiState snapshot() const { return state_; }
    [[nodiscard]] const FrameLog& frame_log() const { return log_; }
    void set_state_changed(StateChanged changed);
    void clear_frame_log();

    void update_ports(std::vector<PortInfo> ports);
    void refresh_ports();
    bool select_port(std::string_view name);
    bool open_port();
    void close_port();
    void set_text(std::string text);
    void set_volume_level(int level);
    void set_speed_level(int level);
    bool set_sound_selection(SoundSelection selection);
    void reset_sound_selection();
    void set_preferences(UiPreferences preferences);
    void set_show_bluetooth_ports(bool enabled);
    bool add_quick_phrase(std::string text);
    void clear_recent_history();

    bool send_speech();
    bool test_connection();
    bool apply_volume();
    bool apply_speed();
    bool apply_sound();
    bool read_configuration();

private:
    using Step = SerialTransaction::Step;
    struct Submission {
        Configuration values{};
        int level = 0;
        std::string speech;
    };

    void emit_state();
    void show_notice(NoticeTone tone, std::string message, bool validation = false);
    void show_text_validation();
    void choose_port();
    void disconnect();
    void transport_lost(std::string message);
    bool operation_available();
    bool begin(Operation operation, std::vector<Step> steps, std::string success,
               std::optional<Submission> submission = {});
    void finish(bool success, std::string message);
    std::vector<Step> initialization_steps() const;
    bool apply_level(Operation operation, int level);
    void start_wait(int timeout_ms);
    void arm_wait_tick();
    void cancel_wait_tick();
    void stop_wait();
    void sync_sound_selection();

    IScheduler& scheduler_;
    std::shared_ptr<ISerialTransport> transport_;
    FrameLog log_;
    StateChanged changed_;
    PortEnumerator enumerate_ports_;
    UiState state_;
    EncodedText encoded_;
    std::string preferred_selection_;
    std::string success_message_;
    std::optional<Submission> submission_;
    std::shared_ptr<int> lifetime_ = std::make_shared<int>(0);
    std::optional<IScheduler::Ticket> wait_timer_;
    Milliseconds wait_start_ms_ = 0;
    std::uint64_t wait_generation_ = 0;
    bool port_was_missing_ = false;
    bool disconnecting_ = false;
    SerialTransaction transaction_;
};

}
