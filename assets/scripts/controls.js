export const $ = id => document.getElementById(id);
export const clamp = (value, minimum, maximum) => Math.min(Math.max(value, minimum), maximum);

export const clock = new Intl.DateTimeFormat("zh-CN", {
  hour: "2-digit", minute: "2-digit", second: "2-digit", hourCycle: "h23"
});

export class Slider {
  constructor(id, label, onChange) {
    this.element = $(id);
    this.label = label;
    const track = document.createElement("div");
    track.className = "slider-track";
    track.innerHTML = '<div class="slider-fill"></div>';
    this.ticks = Array.from({ length: 5 }, (_, index) => {
      const tick = document.createElement("span");
      tick.className = "tick";
      tick.style.left = index * 25 + "%";
      track.append(tick);
      return tick;
    });
    this.knob = document.createElement("span");
    this.knob.className = "knob";
    track.append(this.knob);
    track.ariaHidden = "true";
    this.element.append(track);
    this.set(0);
    const change = value => {
      const changed = value !== this.value;
      this.set(value);
      if (changed) onChange(value);
    };
    let pointer;
    let start;
    const position = event => {
      const { left, width } = track.getBoundingClientRect();
      return Math.round(clamp((event.clientX - left) / width, 0, 1) * 4);
    };
    this.element.addEventListener("pointerdown", event => {
      if (event.button !== 0 || this.disabled || pointer !== undefined) return;
      pointer = event.pointerId;
      start = event.clientX;
      this.element.focus();
      this.element.setPointerCapture(pointer);
      change(position(event));
    });
    this.element.addEventListener("pointermove", event => {
      if (event.pointerId !== pointer || this.disabled) return;
      if (Math.abs(event.clientX - start) > 2) this.element.classList.add("dragging");
      if (this.element.classList.contains("dragging")) change(position(event));
    });
    this.element.addEventListener("lostpointercapture", () => {
      pointer = undefined;
      this.element.classList.remove("dragging");
    });
    this.element.addEventListener("keydown", event => {
      const offsets = { ArrowLeft: -1, ArrowDown: -1, ArrowUp: 1, ArrowRight: 1 };
      if (this.disabled) return;
      let next;
      if (event.key === "Home") next = 0;
      else if (event.key === "End") next = 4;
      else if (Object.hasOwn(offsets, event.key)) next = clamp(this.value + offsets[event.key], 0, 4);
      else return;
      event.preventDefault();
      change(next);
    });
  }

  set(value) {
    if (!Number.isInteger(value) || value < 0 || value > 4) throw new RangeError("档位超出范围");
    this.value = value;
    this.element.style.setProperty("--position", value * 25 + "%");
    this.element.setAttribute("aria-valuenow", value + 1);
    this.element.setAttribute("aria-valuetext", "第 " + (value + 1) + " 档");
    this.element.dataset.hint = this.label + " · 第 " + (value + 1) + " 档";
    this.knob.textContent = value + 1;
    this.ticks.forEach((tick, index) => tick.classList.toggle("active", index <= value));
  }

  disable(disabled) {
    this.disabled = disabled;
    this.element.setAttribute("aria-disabled", disabled);
    this.element.tabIndex = disabled ? -1 : 0;
  }
}

const tips = [
  "按回车发送文本 · F5 刷新串口",
  "音量、语速选好档位后点击设置",
  "音色音调一起设置 · 读取配置同步模块参数",
  "拖动标题移动窗口 · Alt+F4 关闭"
];

export class NoticeCarousel {
  constructor() {
    this.footer = $("notice");
    this.button = $("notice-pages");
    this.line = $("notice-line");
    this.counter = $("notice-count");
    this.measure = document.createElement("canvas").getContext("2d");
    this.measure.font = "12px WenKai";
    this.segmenter = new Intl.Segmenter("zh-CN", { granularity: "word" });
    this.pages = [];
    this.index = 0;
    this.button.addEventListener("click", () => this.turn(1));
    this.button.addEventListener("keydown", event => {
      if (event.key !== "ArrowLeft" && event.key !== "ArrowRight") return;
      event.preventDefault();
      this.turn(event.key === "ArrowLeft" ? -1 : 1);
    });
    const pause = () => this.schedule();
    for (const event of ["pointerenter", "pointerleave", "focusin", "focusout"]) {
      this.footer.addEventListener(event, pause);
    }
    window.addEventListener("blur", pause);
    window.addEventListener("focus", pause);
    document.addEventListener("visibilitychange", pause);
  }

  split(message) {
    const pages = [];
    const width = this.line.clientWidth;
    const fits = text => this.measure.measureText(text).width <= width;
    let line = "";
    for (const { segment } of this.segmenter.segment(message)) {
      if (fits(line + segment)) {
        line += segment;
        continue;
      }
      if (line.trim()) pages.push(line.trim());
      line = segment.trimStart();
      while (line && !fits(line)) {
        const characters = Array.from(line);
        let count = 1;
        while (count < characters.length && fits(characters.slice(0, count + 1).join(""))) count++;
        pages.push(characters.slice(0, count).join(""));
        line = characters.slice(count).join("");
      }
    }
    if (line.trim()) pages.push(line.trim());
    return pages;
  }

  update(message, tone, announcement = message) {
    if (this.message === message && this.tone === tone && this.announcement === announcement) return;
    const ticking = tone === "busy" && this.tone === tone && announcement === this.announcement;
    this.message = message;
    this.tone = tone;
    this.announcement = announcement;
    this.pages = this.split(message).map(text => ({ text, tone }));
    if (tone !== "busy") this.pages.push(...tips.map(text => ({ text, tone: "info" })));
    this.index = 0;
    this.paint(!ticking && Boolean(this.line.firstElementChild));
    for (const [id, value] of [
      ["announce", tone === "error" ? "" : announcement],
      ["announce-error", tone === "error" ? announcement : ""]
    ]) {
      const region = $(id);
      if (region.textContent !== value) region.textContent = value;
    }
    this.schedule();
  }

  turn(direction) {
    if (this.pages.length < 2) return;
    this.index = (this.index + direction + this.pages.length) % this.pages.length;
    this.paint(true);
    this.schedule();
  }

  paint(animate) {
    const page = this.pages[this.index];
    const old = this.line.lastElementChild;
    this.footer.dataset.tone = page.tone;
    this.counter.textContent = this.pages.length > 1 ? (this.index + 1) + "/" + this.pages.length : "";
    const label = page.tone === "busy"
      ? this.announcement : page.text + (this.pages.length > 1 ? " · 点击翻页" : "");
    if (this.button.getAttribute("aria-label") !== label) this.button.setAttribute("aria-label", label);
    if (!animate && old) {
      old.textContent = page.text;
      return;
    }
    const current = document.createElement("span");
    current.className = "notice-page";
    current.textContent = page.text;
    this.line.append(current);
    if (!old) return;
    const style = getComputedStyle(document.documentElement);
    const options = { duration: parseFloat(style.getPropertyValue("--notice-time")), easing: style.getPropertyValue("--ease").trim() };
    if (options.duration === 0) {
      old.remove();
      return;
    }
    for (const node of Array.from(this.line.children)) {
      if (node !== old && node !== current) node.remove();
    }
    current.animate([{ opacity: 0, transform: "translateY(7px)" }, { opacity: 1, transform: "none" }], options);
    old.animate([{ opacity: 1, transform: "none" }, { opacity: 0, transform: "translateY(-7px)" }], options)
      .addEventListener("finish", () => old.remove());
  }

  schedule() {
    clearTimeout(this.timer);
    if (this.pages.length < 2 || document.hidden || !document.hasFocus()
        || this.footer.matches(":hover, :focus-within")) return;
    this.timer = setTimeout(() => this.turn(1), 4000);
  }
}
