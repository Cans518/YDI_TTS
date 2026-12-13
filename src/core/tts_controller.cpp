#include "core/tts_controller.hpp"

#include <utf8.h>

#include <algorithm>
#include <ranges>
#include <tuple>

namespace ydi {
namespace {

SerialTransaction::Step status_query()
{
    return {status_query_frame(), "检测模块响应"};
}

bool has_port(const std::vector<PortInfo>& ports, std::string_view name)
{
    return std::ranges::find(ports, name, &PortInfo::name) != ports.end();
}

}

bool PortInfo::valid() const
{
    return !name.empty() && utf8::is_valid(name) && utf8::is_valid(description);
}

std::string SpeechWait::detail() const
{
    return "等待模块确认 · 最多 " + std::to_string((budget_ms + 999) / 1000) + " 秒 · 已等待 "
        + std::to_string(elapsed_ms / 1000) + " 秒";
}

std::string_view UiState::send_label() const
{
    if (operation == Operation::Speech)
        return speech_wait ? "等待中" : "准备中";
    return "发送";
}

std::string UiState::byte_count_label() const
{
    return std::to_string(encoded_bytes) + "/500 字节";
}

std::string_view UiState::connection_detail() const
{
    if (!connected())
        return "串口未连接";
    return last_module_response_ms ? "最近模块响应时间" : "串口已打开（尚未收到模块响应）";
}

TtsController::TtsController(std::shared_ptr<ISerialTransport> transport, IScheduler& scheduler,
                             UiPreferences preferences, StateChanged changed, PortEnumerator enumerate_ports)
    : scheduler_(scheduler), transport_(std::move(transport)), changed_(std::move(changed)),
      enumerate_ports_(std::move(enumerate_ports)), encoded_(encode_text(std::string_view{})),
      transaction_(transport_, scheduler_, &log_, {
          .progress = [this](std::string_view description, std::size_t step, std::size_t total) {
              show_notice(NoticeTone::Busy, std::string(description) + "…  " + std::to_string(step)
                          + " / " + std::to_string(total));
              emit_state();
          },
          .waiting = [this](std::size_t step, std::size_t total, int timeout) {
              if (state_.operation == Operation::Speech && step == total)
                  start_wait(timeout);
          },
          .module_response = [this](Milliseconds time) {
              state_.last_module_response_ms = time;
              if (state_.speech_wait)
                  cancel_wait_tick();
              emit_state();
          },
          .finished = [this](bool success, std::string message) { finish(success, std::move(message)); },
          .transport_lost = [this](std::string reason) { transport_lost(std::move(reason)); }
      })
{
    if (preferences.recent_history.size() > UiPreferences::RecentHistoryLimit)
        preferences.recent_history.resize(UiPreferences::RecentHistoryLimit);
    state_.preferences = std::move(preferences);
    if (state_.preferences.remember_preferred_port)
        preferred_selection_ = state_.preferences.preferred_port;
}

TtsController::~TtsController()
{
    changed_ = {};
    lifetime_.reset();
    disconnect();
}

void TtsController::set_state_changed(StateChanged changed)
{
    changed_ = std::move(changed);
    emit_state();
}

void TtsController::emit_state()
{
    if (auto callback = changed_)
        callback(state_);
}

void TtsController::clear_frame_log()
{
    log_.clear();
    emit_state();
}

void TtsController::show_notice(NoticeTone tone, std::string message, bool validation)
{
    state_.tone = tone;
    state_.notice = std::move(message);
    state_.validation_notice = validation;
}

void TtsController::choose_port()
{
    if (state_.connected()) {
        state_.selected_port = state_.connected_port;
    } else if (has_port(state_.ports, preferred_selection_)) {
        state_.selected_port = preferred_selection_;
    } else {
        state_.selected_port = state_.ports.empty() ? std::string{} : state_.ports.front().name;
    }
}

void TtsController::update_ports(std::vector<PortInfo> ports)
{
    std::erase_if(ports, [](const PortInfo& port) { return !port.valid(); });
    std::ranges::sort(ports, [](const PortInfo& left, const PortInfo& right) {
        return std::tie(left.name, left.description) < std::tie(right.name, right.description);
    });
    ports.erase(std::unique(ports.begin(), ports.end(), [](const PortInfo& left, const PortInfo& right) {
        return left.name == right.name;
    }), ports.end());
    if (ports == state_.ports)
        return;

    const bool reappeared = !preferred_selection_.empty() && !has_port(state_.ports, preferred_selection_)
        && has_port(ports, preferred_selection_) && port_was_missing_;
    state_.ports = std::move(ports);
    if (preferred_selection_.empty() && !state_.ports.empty())
        preferred_selection_ = state_.ports.front().name;
    if (!preferred_selection_.empty())
        port_was_missing_ = !has_port(state_.ports, preferred_selection_);
    if (port_was_missing_)
        state_.hotplug_notice.clear();
    if (state_.connected() && !has_port(state_.ports, state_.connected_port)) {
        disconnect();
        show_notice(NoticeTone::Error, "串口设备已拔出，请重新连接。");
    }
    choose_port();
    if (reappeared && !state_.connected()) {
        state_.hotplug_notice = "检测到串口设备，可点击打开";
        if (state_.tone != NoticeTone::Error && !state_.busy())
            show_notice(NoticeTone::Info, state_.hotplug_notice);
    }
    emit_state();
}

void TtsController::refresh_ports()
{
    const auto enumerate = enumerate_ports_;
    if (!enumerate)
        return;
    const std::weak_ptr life = lifetime_;
    const bool include_bluetooth = state_.preferences.show_bluetooth_ports;
    auto ports = enumerate(include_bluetooth);
    if (life.expired() || !ports || include_bluetooth != state_.preferences.show_bluetooth_ports)
        return;
    if (!include_bluetooth && state_.connected() && !has_port(*ports, state_.connected_port)) {
        const auto connected = state_.connected_port;
        auto all_ports = enumerate(true);
        if (life.expired() || !all_ports || state_.connected_port != connected
            || state_.preferences.show_bluetooth_ports)
            return;
        const auto active = std::ranges::find(*all_ports, connected, &PortInfo::name);
        if (active != all_ports->end())
            ports->push_back(std::move(*active));
    }
    update_ports(std::move(*ports));
}

bool TtsController::select_port(std::string_view name)
{
    if (state_.connected() || !has_port(state_.ports, name))
        return false;
    preferred_selection_ = name;
    port_was_missing_ = false;
    state_.selected_port = preferred_selection_;
    state_.hotplug_notice.clear();
    if (state_.preferences.remember_preferred_port)
        state_.preferences.preferred_port = preferred_selection_;
    emit_state();
    return true;
}

bool TtsController::open_port()
{
    if (state_.connected() || disconnecting_)
        return false;
    const auto name = state_.selected_port;
    if (name.empty()) {
        show_notice(NoticeTone::Error, "未检测到可用串口，请检查 USB 连接与驱动。");
        emit_state();
        return false;
    }

    transaction_.renew_connection();
    if (!transport_ || !transport_->open(name, SerialSettings{}) || !transport_->is_open()
        || !transport_->can_read() || !transport_->can_write()) {
        const auto reason = transport_ ? transport_->error_message() : "串口不可用";
        if (transport_ && transport_->is_open())
            transport_->close();
        show_notice(NoticeTone::Error, "无法打开 " + name + "：" + reason);
        emit_state();
        return false;
    }
    state_.connected_port = name;
    state_.last_module_response_ms.reset();
    state_.hotplug_notice.clear();
    preferred_selection_ = name;
    port_was_missing_ = false;
    if (state_.preferences.remember_preferred_port)
        state_.preferences.preferred_port = name;
    ++state_.focus_text_request;
    show_notice(NoticeTone::Success, "已连接 " + name + "，可直接播报或测试连接。");
    emit_state();
    return true;
}

void TtsController::disconnect()
{
    disconnecting_ = true;
    transaction_.renew_connection();
    stop_wait();
    state_.connected_port.clear();
    state_.last_module_response_ms.reset();
    transaction_.cancel();
    if (transport_ && transport_->is_open())
        transport_->close();
    state_.operation = Operation::None;
    state_.submitted.reset();
    submission_.reset();
    state_.volume.confirmed_level.reset();
    state_.volume.badge = ParameterBadge::None;
    state_.speed.confirmed_level.reset();
    state_.speed.badge = ParameterBadge::None;
    disconnecting_ = false;
    choose_port();
}

void TtsController::close_port()
{
    disconnect();
    show_notice(NoticeTone::Info, "串口已关闭，可重新选择设备。");
    emit_state();
}

void TtsController::transport_lost(std::string message)
{
    if (!state_.connected() || disconnecting_)
        return;
    disconnect();
    show_notice(NoticeTone::Error, "设备连接中断：" + message + " 请检查后重新连接。");
    emit_state();
}

void TtsController::set_text(std::string text)
{
    state_.text = std::move(text);
    encoded_ = encode_text(state_.text);
    state_.text_error = encoded_.error;
    state_.encoded_bytes = encoded_.bytes.size();
    if (!state_.busy())
        show_text_validation();
    emit_state();
}

void TtsController::show_text_validation()
{
    if (!encoded_.valid())
        show_notice(NoticeTone::Error, std::string(encoded_.message()), true);
    else if (state_.validation_notice)
        show_notice(NoticeTone::Info, state_.connected() ? "文本已就绪，按回车或点击发送播报。" : UiState::InitialNotice);
}

void TtsController::set_volume_level(int level)
{
    state_.volume.pending = std::clamp(level, 0, 4);
    emit_state();
}

void TtsController::set_speed_level(int level)
{
    state_.speed.pending = std::clamp(level, 0, 4);
    emit_state();
}

bool TtsController::set_sound_selection(SoundSelection selection)
{
    if (selection.voice_id < 0 || selection.voice_id > 255 || selection.pitch_level < 0 || selection.pitch_level > 4)
        return false;
    state_.pending_sound = selection;
    emit_state();
    return true;
}

void TtsController::sync_sound_selection()
{
    state_.pending_sound = {state_.confirmed.voice_id, nearest_level(state_.confirmed.pitch, PitchValues)};
}

void TtsController::reset_sound_selection()
{
    sync_sound_selection();
    emit_state();
}

void TtsController::set_preferences(UiPreferences preferences)
{
    if (preferences.recent_history.size() > UiPreferences::RecentHistoryLimit)
        preferences.recent_history.resize(UiPreferences::RecentHistoryLimit);
    if (preferences.remember_preferred_port) {
        if (preferences.preferred_port.empty())
            preferences.preferred_port = preferred_selection_;
        else if (!state_.connected() && preferences.preferred_port != preferred_selection_) {
            preferred_selection_ = preferences.preferred_port;
            port_was_missing_ = !has_port(state_.ports, preferred_selection_);
            choose_port();
        }
    } else {
        preferences.preferred_port.clear();
    }
    const bool filter_changed = state_.preferences.show_bluetooth_ports != preferences.show_bluetooth_ports;
    state_.preferences = std::move(preferences);
    const std::weak_ptr life = lifetime_;
    emit_state();
    if (!life.expired() && filter_changed)
        refresh_ports();
}

void TtsController::set_show_bluetooth_ports(bool enabled)
{
    if (state_.preferences.show_bluetooth_ports == enabled)
        return;
    auto preferences = state_.preferences;
    preferences.show_bluetooth_ports = enabled;
    set_preferences(std::move(preferences));
}

bool TtsController::add_quick_phrase(std::string text)
{
    if (state_.preferences.quick_phrases.size() >= UiPreferences::QuickPhraseLimit
        || text.size() > UiPreferences::QuickPhraseByteLimit
        || !encode_text(text).valid() || std::ranges::find(state_.preferences.quick_phrases, text)
            != state_.preferences.quick_phrases.end())
        return false;
    state_.preferences.quick_phrases.push_back(std::move(text));
    emit_state();
    return true;
}

void TtsController::clear_recent_history()
{
    state_.preferences.recent_history.clear();
    emit_state();
}

bool TtsController::operation_available()
{
    if (state_.busy())
        return false;
    if (state_.connected() && transport_ && transport_->is_open())
        return true;
    show_notice(NoticeTone::Error, "请先打开串口以连接模块。");
    emit_state();
    return false;
}

bool TtsController::begin(Operation operation, std::vector<Step> steps, std::string success,
                          std::optional<Submission> submission)
{
    if (steps.empty())
        return false;
    state_.operation = operation;
    success_message_ = std::move(success);
    submission_ = std::move(submission);
    if (submission_ && operation != Operation::Speech)
        state_.submitted = submission_->values;

    show_notice(NoticeTone::Busy, steps.front().description + "…");
    const std::weak_ptr life = lifetime_;
    const bool started = transaction_.start(std::move(steps));
    if (life.expired())
        return started;
    if (!started) {
        state_.operation = Operation::None;
        state_.submitted.reset();
        submission_.reset();
        show_notice(NoticeTone::Error, "操作启动失败，请重新连接串口。");
        emit_state();
        return false;
    }
    // A paced start can defer the first progress notification.
    if (state_.busy())
        emit_state();
    return true;
}

std::vector<TtsController::Step> TtsController::initialization_steps() const
{
    return {
        {text_frame(pitch_value_command(state_.confirmed.pitch)), "设置音调"},
        {text_frame(voice_id_command(state_.confirmed.voice_id)), "设置音色"}
    };
}

bool TtsController::send_speech()
{
    if (state_.busy())
        return false;
    if (!encoded_.valid()) {
        show_text_validation();
        ++state_.focus_text_request;
        emit_state();
        return false;
    }
    if (!operation_available())
        return false;
    auto steps = initialization_steps();
    const auto timeout = speech_timeout_ms(static_cast<std::ptrdiff_t>(encoded_.bytes.size()), state_.confirmed.speed);
    steps.push_back({text_frame(encoded_.bytes), "发送播报文本", SerialTransaction::Reply::SpeechAcknowledgement, timeout});
    return begin(Operation::Speech, std::move(steps), "播报指令已送达，模块开始合成。", Submission{.speech = state_.text});
}

bool TtsController::test_connection()
{
    if (!operation_available())
        return false;
    auto steps = initialization_steps();
    steps.insert(steps.begin(), status_query());
    return begin(Operation::Test, std::move(steps), "连接正常，语音模块已就绪。");
}

bool TtsController::apply_volume() { return apply_level(Operation::Volume, state_.volume.pending); }
bool TtsController::apply_speed() { return apply_level(Operation::Speed, state_.speed.pending); }

bool TtsController::apply_level(Operation operation, int level)
{
    if (!operation_available())
        return false;
    Submission submission{.values = state_.confirmed, .level = level};
    const auto index = static_cast<std::size_t>(level);
    const bool volume = operation == Operation::Volume;
    if (volume)
        submission.values.volume = VolumeValues[index];
    else
        submission.values.speed = SpeedValues[index];
    auto steps = initialization_steps();
    steps.insert(steps.begin(), status_query());
    steps.push_back({text_frame(volume ? volume_command(level) : speed_command(level)), volume ? "应用音量" : "应用语速"});
    const std::string label = volume ? "音量" : "语速";
    return begin(operation, std::move(steps), label + "已设为第 " + std::to_string(level + 1) + " 档。",
                 std::move(submission));
}

bool TtsController::apply_sound()
{
    if (!operation_available())
        return false;
    const auto [voice_id, pitch_level] = state_.pending_sound;
    Submission submission{.values = state_.confirmed, .level = pitch_level};
    submission.values.voice_id = voice_id;
    submission.values.pitch = PitchValues[static_cast<std::size_t>(pitch_level)];
    return begin(Operation::Sound, {status_query(),
                    {text_frame(pitch_command(pitch_level) + voice_id_command(voice_id)), "应用音色与音调"}},
                 "已切换为 " + voice_id_label(voice_id) + " · 音调第 " + std::to_string(pitch_level + 1) + " 档。",
                 std::move(submission));
}

bool TtsController::read_configuration()
{
    if (!operation_available())
        return false;
    return begin(Operation::ReadConfiguration,
                 {{read_configuration_frame(), "读取配置", SerialTransaction::Reply::Configuration,
                   ReadConfigurationTimeoutMs}}, "配置已读取。");
}

void TtsController::finish(bool success, std::string message)
{
    if (disconnecting_)
        return;

    if (success && state_.operation == Operation::ReadConfiguration) {
        if (const auto config = parse_configuration(transaction_.response())) {
            state_.confirmed = *config;
            const int volume = nearest_level(config->volume, VolumeValues);
            const int speed = nearest_level(config->speed, SpeedValues);
            state_.volume = {volume, volume, ParameterBadge::Read};
            state_.speed = {speed, speed, ParameterBadge::Read};
            sync_sound_selection();
        } else {
            success = false;
            message = "读取配置失败：模块返回的数据不完整。";
        }
    }

    if (!success) {
        disconnect();
        show_notice(NoticeTone::Error, std::move(message));
    } else {
        if (submission_) {
            if (state_.operation == Operation::Speech) {
                state_.preferences.record_speech(std::move(submission_->speech));
            } else {
                state_.confirmed = submission_->values;
                if (state_.operation == Operation::Volume || state_.operation == Operation::Speed) {
                    auto& level = state_.operation == Operation::Volume ? state_.volume : state_.speed;
                    level.confirmed_level = submission_->level;
                    level.badge = ParameterBadge::Applied;
                }
            }
        }
        stop_wait();
        submission_.reset();
        state_.submitted.reset();
        state_.operation = Operation::None;
        show_notice(NoticeTone::Success, std::move(success_message_));
        if (encoded_.error != TextError::Empty)
            show_text_validation();
    }
    emit_state();
}

void TtsController::start_wait(int timeout_ms)
{
    wait_start_ms_ = scheduler_.now_ms();
    state_.speech_wait = SpeechWait{timeout_ms, 0};
    state_.notice = state_.speech_wait->detail();
    arm_wait_tick();
    emit_state();
}

void TtsController::arm_wait_tick()
{
    constexpr auto second = 1000;
    const auto delay = second - (scheduler_.now_ms() - wait_start_ms_) % second;
    wait_timer_ = scheduler_.schedule_after(delay, [this, life = std::weak_ptr(lifetime_), generation = wait_generation_] {
        if (life.expired() || wait_generation_ != generation)
            return;
        wait_timer_.reset();
        state_.speech_wait->elapsed_ms = scheduler_.now_ms() - wait_start_ms_;
        state_.notice = state_.speech_wait->detail();
        arm_wait_tick();
        emit_state();
    });
}

void TtsController::cancel_wait_tick()
{
    ++wait_generation_;
    if (wait_timer_) {
        scheduler_.cancel(*wait_timer_);
        wait_timer_.reset();
    }
}

void TtsController::stop_wait()
{
    cancel_wait_tick();
    state_.speech_wait.reset();
}

}
