import { $, clock, NoticeCarousel, Slider } from "./controls.js";
import {
  activeDrawer, closeDrawer, closePopover, handleOverlayKey, isPopoverOpen,
  openMenu, openOptions, openPhrases, showDrawer, updateHint
} from "./overlays.js";

const rpc = window.saucer.exposed;
const input = $("text");
const soundDrawer = $("sound-drawer");
const frameDrawer = $("frame-drawer");
const notice = new NoticeCarousel();
const pendingLevels = new Map();
let state;
let focusRequest = 0;
let editingComposition = false;
let soundDraft;
let frameLog;
let command = Promise.resolve();
let textInFlight;
let lastQueuedText;

function run(task) {
  const result = command.then(task);
  command = result.catch(error => {
    console.error(error);
    notice.update("操作未完成，请重试。", "error");
  });
  return result;
}

function setLevel(name, value) {
  const pending = { value };
  pendingLevels.set(name, pending);
  $(name + "-value").textContent = (value + 1) + " / 5";
  updateHint($(name));
  run(() => rpc["set_" + name + "_level"](value)).then(() => {
    pending.done = true;
    if (state[name].pending === value && pendingLevels.get(name) === pending) pendingLevels.delete(name);
  }).catch(() => {
    if (pendingLevels.get(name) === pending) pendingLevels.delete(name);
    renderLevel(name);
  });
}

const levels = Object.fromEntries(["volume", "speed"].map(name => [
  name, new Slider(name, $(name + "-label").textContent, value => setLevel(name, value))
]));
const pitch = new Slider("pitch", "音调", value => {
  soundDraft.pitch_level = value;
  soundDraft.edited = true;
  renderSound();
  updateHint($("pitch"));
});

function currentText() {
  // Keep native validation authoritative and preserve the text captured when Send is invoked.
  if (lastQueuedText !== input.value) {
    const value = input.value;
    lastQueuedText = value;
    const request = run(() => rpc.set_text(value));
    textInFlight = request;
    request.catch(() => {
      if (textInFlight === request) lastQueuedText = undefined;
    }).finally(() => {
      if (textInFlight === request) textInFlight = undefined;
    });
  }
  return textInFlight;
}

function editText() {
  if (!editingComposition) currentText();
  renderText();
}

function fillText(value) {
  input.value = value;
  editText();
  input.focus();
  input.setSelectionRange(value.length, value.length);
}

function send() {
  if (editingComposition || !state.can_operate || !input.value.trim()) return;
  const validation = currentText();
  run(async () => {
    await validation;
    await rpc.send_speech();
  });
}

function renderText() {
  const matches = input.value === state.text;
  const invalid = matches && ["unsupported", "too_long"].includes(state.text_error);
  $("bytes").textContent = matches && state.text_error === "unsupported" ? "不支持字符" : state.byte_count_label;
  $("bytes").dataset.invalid = invalid;
  input.setAttribute("aria-invalid", invalid);
  $("clear-text").disabled = !input.value;
  $("send").disabled = !state.can_operate || !input.value.trim() || (matches && !state.can_send);
  $("send").textContent = state.send_label;
}

function renderLevel(name) {
  const level = state[name];
  const pending = pendingLevels.get(name);
  if (pending?.done && pending.value === level.pending) pendingLevels.delete(name);
  const value = pendingLevels.get(name)?.value ?? level.pending;
  levels[name].set(value);
  levels[name].disable(!state.can_operate);
  updateHint($(name));
  $(name + "-value").textContent = (value + 1) + " / 5";
  const button = $("apply-" + name);
  button.disabled = !state.can_operate;
  const badge = value === level.pending ? level.badge : "none";
  button.textContent = { applied: "已设置", read: "已读取", none: "设置" }[badge];
}

function renderNotice() {
  if (state.preferences_error) {
    notice.update(state.preferences_error, "error");
  } else if (state.speech_wait) {
    const { budget_ms, elapsed_ms } = state.speech_wait;
    notice.update("等待确认 · " + Math.floor(elapsed_ms / 1000) + " / " + Math.ceil(budget_ms / 1000) + " 秒",
      "busy", "等待模块确认");
  } else if (state.hotplug_notice && state.tone === "info" && !state.connected) {
    notice.update(state.hotplug_notice, "info");
  } else if (state.tone === "success" && state.notice === "配置已读取。") {
    const { volume, speed, pitch, voice_id } = state.confirmed;
    const voice = state.voices.find(item => item.id === voice_id).label.replace(/童声$/, "童");
    notice.update("已读取: 音量 " + volume + " · 语速 " + speed + " · 音调 " + pitch + " · " + voice, "success");
  } else {
    notice.update(state.notice, state.tone);
  }
}

function render(next) {
  document.documentElement.dataset.theme = next.resolved_theme;
  state = next;
  $("workspace").dataset.connected = state.connected;
  renderText();

  const connection = $("connection");
  connection.dataset.connected = state.connected;
  $("connected-label").textContent = state.connected ? "已连接" : "未连接";
  connection.dataset.hint = state.last_module_response_ms === null
    ? state.connection_detail : "最近响应 " + clock.format(state.clock_offset_ms + state.last_module_response_ms);
  updateHint(connection);

  const selected = state.ports.find(port => port.name === state.selected_port);
  $("port-value").textContent = selected ? portLabel(selected) : "暂无串口";
  $("port").disabled = state.connected || state.busy || !state.ports.length;
  $("refresh").disabled = $("menu-refresh").disabled = state.busy;
  $("toggle-port").disabled = !state.connected && !state.can_open;
  $("toggle-port").textContent = state.connected ? "关闭串口" : "打开串口";
  $("toggle-port").classList.toggle("red", state.connected);
  $("toggle-port").classList.toggle("green", !state.connected);
  for (const name of ["test", "sound", "read", "apply-sound"]) $(name).disabled = !state.can_operate;
  $("read").textContent = state.operation === "read_configuration" ? "读取中" : "读取配置";
  for (const name of Object.keys(levels)) renderLevel(name);

  const preferences = state.preferences;
  $("pin").setAttribute("aria-pressed", preferences.always_on_top);
  $("menu-pin").setAttribute("aria-checked", preferences.always_on_top);
  $("remember").setAttribute("aria-checked", preferences.remember_preferred_port);
  for (const button of $("settings").querySelectorAll("[data-theme-mode]")) {
    button.setAttribute("aria-checked", button.dataset.themeMode === preferences.theme);
  }

  if (activeDrawer() === soundDrawer) {
    if (!soundDraft.edited) soundDraft = { ...state.confirmed_sound };
    renderSound();
  }
  if (isPopoverOpen($("phrase-panel"))) renderPhrases();
  renderNotice();
  if (state.focus_text_request !== focusRequest) {
    focusRequest = state.focus_text_request;
    if (!activeDrawer()) input.focus({ preventScroll: true });
  }
}

function portLabel(port) {
  return port.name + (port.description ? " · " + port.description : "");
}

function renderSound() {
  const voice = state.voices.find(item => item.id === soundDraft.voice_id);
  $("voice-value").textContent = voice?.label ?? ("模块音色 · ID " + soundDraft.voice_id);
  $("voice").dataset.hint = "选择音色";
  pitch.set(soundDraft.pitch_level);
  $("pitch-value").textContent = "音调 " + (soundDraft.pitch_level + 1) + " / 5";
}

function openSound() {
  soundDraft = { ...state.confirmed_sound };
  renderSound();
  showDrawer(soundDrawer, $("sound"), $("voice"));
}

function renderFrames(log) {
  frameLog = log;
  if (activeDrawer() !== frameDrawer) return;
  const list = $("frame-list");
  const follow = list.scrollHeight - list.scrollTop - list.clientHeight < 4;
  list.replaceChildren(...log.entries.map(frame => {
    const row = document.createElement("li");
    const direction = document.createElement("span");
    direction.className = "direction " + frame.direction;
    direction.textContent = frame.direction.toUpperCase();
    const time = document.createElement("time");
    const timestamp = new Date(state.clock_offset_ms + frame.timestamp_ms);
    time.dateTime = timestamp.toISOString();
    time.textContent = clock.format(timestamp) + "." + String(timestamp.getMilliseconds()).padStart(3, "0");
    const code = document.createElement("code");
    code.textContent = frame.hex;
    row.append(direction, time, code);
    return row;
  }));
  $("copy-frames").disabled = $("clear-frames").disabled = !log.entries.length;
  if (follow) list.scrollTop = list.scrollHeight;
  frameStatus(log.entries.length ? "" : "暂无收发帧。");
}

function frameStatus(message) {
  $("frame-status").textContent = message;
  $("frame-status").hidden = !message;
}

function openFrames(anchor) {
  showDrawer(frameDrawer, anchor, $("close-frames"));
  if (frameLog) renderFrames(frameLog);
  run(async () => renderFrames(await rpc.get_frame_log()));
}

const phraseGroups = new Map();
function renderPhrases() {
  const { quick_phrases, quick_phrase_limit, recent_history } = state.preferences;
  $("add-phrase").disabled = !input.value.trim() || quick_phrases.includes(input.value)
    || quick_phrases.length >= quick_phrase_limit || (state.text === input.value && state.text_error !== "none");
  $("clear-history").disabled = !recent_history.length;
  for (const [id, texts, empty] of [
    ["favorites", quick_phrases, "暂无收藏短语"], ["history", recent_history, "暂无播报历史"]
  ]) {
    const key = JSON.stringify(texts);
    if (phraseGroups.get(id) === key) continue;
    phraseGroups.set(id, key);
    const list = $(id);
    const focused = list.contains(document.activeElement);
    list.replaceChildren(...texts.map(text => {
      const row = document.createElement("li");
      const fill = document.createElement("button");
      fill.textContent = text;
      fill.onclick = () => {
        closePopover(false);
        fillText(text);
      };
      row.append(fill);
      if (id === "favorites") {
        const remove = document.createElement("button");
        remove.className = "remove-phrase";
        remove.textContent = "×";
        remove.setAttribute("aria-label", "删除短语 " + text);
        remove.onclick = () => run(() => rpc.remove_quick_phrase(text));
        row.append(remove);
      }
      return row;
    }));
    if (!texts.length) {
      const row = document.createElement("li");
      row.textContent = empty;
      list.append(row);
    }
    if (focused) (list.querySelector("button") ?? $("phrase-panel")).focus();
  }
}

function topMenu(x, y, anchor = $("topbar")) {
  if (activeDrawer()) return;
  openMenu(x, y, anchor);
}

$("topbar").tabIndex = -1;
$("topbar").addEventListener("mousedown", event => {
  if (event.button === 0 && !event.target.closest("button, #connection")) rpc.start_window_drag();
});
for (const button of document.querySelectorAll("[data-link]")) {
  button.onclick = () => run(() => rpc.open_external_url(button.dataset.link));
}
$("shell").addEventListener("contextmenu", event => {
  event.preventDefault();
  if (event.target === input) {
    renderPhrases();
    openPhrases(input, event.clientX, event.clientY);
  } else if (!event.target.closest("#panel, #notice, button, .drawer, .popover") || event.target.closest("#topbar")) {
    topMenu(event.clientX, event.clientY, event.target.closest("button, [tabindex='0']") ?? $("topbar"));
  }
});

$("pin").onclick = $("menu-pin").onclick = () => {
  closePopover();
  run(() => rpc.set_always_on_top(!state.preferences.always_on_top));
};
$("remember").onclick = () => {
  closePopover();
  run(() => rpc.set_remember_preferred_port(!state.preferences.remember_preferred_port));
};
for (const button of $("settings").querySelectorAll("[data-theme-mode]")) {
  button.onclick = () => {
    closePopover();
    run(() => rpc.set_theme(button.dataset.themeMode));
  };
}
$("show-frames").onclick = () => {
  closePopover();
  openFrames(document.activeElement);
};
const refresh = () => { if (!state.busy) run(() => rpc.refresh_ports()); };
$("refresh").onclick = refresh;
$("menu-refresh").onclick = () => { closePopover(); refresh(); };
$("port").onclick = () => openOptions($("port"), state.ports.map(port => ({ id: port.name, label: portLabel(port) })),
  state.selected_port, id => run(() => rpc.select_port(id)));

for (const [id, method] of Object.entries({
  minimize: "minimize_window", "toggle-port": "toggle_port", close: "close_app",
  "apply-volume": "apply_volume", "apply-speed": "apply_speed", test: "test_connection", read: "read_configuration"
})) {
  $(id).onclick = () => run(() => rpc[method]());
}
$("send").onclick = send;
$("clear-text").onclick = () => fillText("");
input.addEventListener("input", editText);
input.addEventListener("compositionstart", () => { editingComposition = true; });
input.addEventListener("compositionend", () => { editingComposition = false; editText(); });
$("phrases").onclick = () => {
  renderPhrases();
  const rect = input.getBoundingClientRect();
  openPhrases($("phrases"), rect.left, rect.bottom + 4);
};
$("add-phrase").onclick = () => {
  const text = input.value;
  closePopover();
  input.focus();
  run(async () => {
    if (await rpc.add_quick_phrase(text)) notice.update("已收藏当前文本。", "success");
  });
};
$("clear-history").onclick = () => run(() => rpc.clear_recent_history());

$("sound").onclick = openSound;
$("cancel-sound").onclick = $("close-frames").onclick = closeDrawer;
$("voice").onclick = () => openOptions($("voice"), state.voices, soundDraft.voice_id, id => {
  soundDraft.voice_id = id;
  soundDraft.edited = true;
  renderSound();
});
$("apply-sound").onclick = () => {
  const { voice_id, pitch_level } = soundDraft;
  closeDrawer();
  run(async () => {
    if (await rpc.set_sound_selection(voice_id, pitch_level)) await rpc.apply_sound();
  });
};
$("copy-frames").onclick = () => run(async () => {
  frameStatus(await rpc.copy_frame_log() ? "已复制收发帧。" : "无法访问剪贴板，请重试。");
});
$("clear-frames").onclick = () => run(() => rpc.clear_frame_log());

document.addEventListener("keydown", event => {
  if (!state || event.isComposing || editingComposition || event.keyCode === 229) return;
  const overlay = handleOverlayKey(event);
  if (event.key === "Escape" && overlay) event.preventDefault();
  if (event.key === "F5") {
    event.preventDefault();
    if (!event.repeat) refresh();
    return;
  }
  if (overlay) return;
  if (event.ctrlKey && event.key.toLowerCase() === "l") {
    event.preventDefault();
    input.focus();
    input.select();
  } else if (event.key === "Enter" && (event.ctrlKey || event.target === input)) {
    event.preventDefault();
    if (!event.repeat) send();
  } else if (event.key === "ContextMenu" || (event.shiftKey && event.key === "F10")) {
    event.preventDefault();
    const rect = event.target.getBoundingClientRect();
    if (event.target === input) {
      renderPhrases();
      openPhrases(input, rect.left, rect.bottom + 4);
    } else {
      topMenu(rect.left, rect.bottom, event.target);
    }
  }
});

function verifyLayout() {
  const root = document.documentElement;
  const boxes = [...$("topbar").querySelectorAll("h1, .brand-links, .badge, .micro")].map(node => node.getBoundingClientRect());
  if (innerWidth !== 520 || innerHeight !== 320 || root.scrollWidth > root.clientWidth
      || root.scrollHeight > root.clientHeight || boxes.at(-1).right > innerWidth - 12
      || boxes.some((box, index) => index && box.left < boxes[index - 1].right)) {
    throw new Error("固定窗口布局验证失败");
  }
}

async function smoke() {
  if (!Array.isArray((await rpc.get_frame_log()).entries) || !/^\d+\.\d+\.\d+$/.test(state.app.version)
      || state.voices.length !== 8 || state.confirmed.volume !== 2 || state.confirmed.speed !== 6
      || state.confirmed.pitch !== 9 || state.confirmed.voice_id !== 56
      || await rpc.open_external_url("file:///C:/Windows")) throw new Error("初始状态验证失败");
  if (state.preferences.show_bluetooth_ports !== false) throw new Error("蓝牙串口默认过滤验证失败");
  await rpc.set_show_bluetooth_ports(true);
  if ((await rpc.get_initial_state()).preferences.show_bluetooth_ports !== true) throw new Error("蓝牙串口 RPC 验证失败");
  await rpc.set_show_bluetooth_ports(false);
  const phrase = '引号 " / 反斜杠 ' + String.fromCharCode(92) + ' / 汉字';
  if (!await rpc.add_quick_phrase(phrase)
      || !(await rpc.get_initial_state()).preferences.quick_phrases.includes(phrase)
      || !await rpc.remove_quick_phrase(phrase)) throw new Error("短语 RPC 验证失败");

  for (const count of ["500/500 字节", "不支持字符"]) {
    $("bytes").textContent = count;
    if ($("bytes").scrollWidth > $("bytes").clientWidth) throw new Error("字节计数胶囊溢出");
    verifyLayout();
  }
  renderText();
  notice.update("返回配置失败，检查连接。".repeat(18), "error");
  if (notice.pages.length <= 5) throw new Error("长提示未分页");
  if ($("announce-error").getAttribute("aria-live") !== "assertive"
      || !$("announce-error").textContent || $("announce").textContent) throw new Error("错误公告优先级错误");
  notice.update("等待确认 · 0 / 6 秒", "busy", "等待模块确认");
  const announcements = new MutationObserver(() => {});
  announcements.observe(notice.button, { attributes: true, attributeFilter: ["aria-label"] });
  announcements.observe($("announce"), { childList: true });
  notice.update("等待确认 · 1 / 6 秒", "busy", "等待模块确认");
  const tickChanges = announcements.takeRecords();
  announcements.disconnect();
  if ($("announce").getAttribute("aria-live") !== "polite" || $("announce").textContent !== "等待模块确认"
      || $("announce-error").textContent || notice.button.getAttribute("aria-label") !== "等待模块确认"
      || tickChanges.length) throw new Error("等待公告重复更新");
  verifyLayout();
  topMenu(innerWidth - 1, innerHeight - 1);
  const menu = $("settings").getBoundingClientRect();
  if (menu.right > innerWidth || menu.bottom > innerHeight) throw new Error("菜单越界");
  closePopover();
  $("sound").disabled = false;
  openSound();
  if (!soundDrawer.classList.contains("open") || !$("workspace").inert) throw new Error("音色抽屉未打开");
  $("voice").click();
  const list = $("options").getBoundingClientRect();
  if ($("options").childElementCount !== 8 || list.right > innerWidth || list.bottom > innerHeight) throw new Error("音色选项布局错误");
  document.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape" }));
  verifyLayout();
  document.dispatchEvent(new KeyboardEvent("keydown", { key: "Escape" }));
  if (document.activeElement !== $("sound") || $("workspace").inert) throw new Error("抽屉关闭后焦点未归还");
  render(state);
  $("sound").disabled = false;
  openSound();
  render(state); // While disconnected the sound anchor becomes disabled.
  closeDrawer();
  if (document.activeElement !== input || $("workspace").inert) throw new Error("抽屉锚点禁用后焦点未回到文本框");
}

async function launch() {
  const background = new Image();
  background.src = "images/background.webp";
  const [, font, initial] = await Promise.all([
    background.decode(), document.fonts.load("16px WenKai", "长风 TTS"), rpc.get_initial_state(),
    ...[...document.querySelectorAll(".brand-links img")].map(image => image.decode())
  ]);
  await document.fonts.ready;
  if (!background.naturalWidth || font.length !== 1) throw new Error("嵌入资源加载失败");

  lastQueuedText = input.value = initial.text;
  window.__YDI_ON_STATE__ = render;
  window.__YDI_ON_FRAMES__ = renderFrames;
  render(initial);
  const demo = state.app.demo_state;
  if (demo.endsWith("sound-drawer")) openSound();
  if (demo === "frame-drawer") openFrames($("topbar"));
  if (demo === "context-menu") topMenu(334, 26);
  if (initial.app.smoke_test) await smoke();
  if (initial.app.verify_layout) verifyLayout();
  await rpc.ui_ready();
}

launch().catch(error => {
  console.error(error);
  notice.update(String(error), "error");
  rpc.ui_failed(String(error));
});
