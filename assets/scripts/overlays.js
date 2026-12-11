import { $, clamp } from "./controls.js";

const shell = $("shell");
const workspace = $("workspace");
const shade = $("shade");
const options = $("options");
const hint = $("hint");
const settings = $("settings");
const phrasePanel = $("phrase-panel");
let floating;
let floatingAnchor;
let dismissFloating;
let drawer;
let drawerAnchor;
let hintAnchor;
let hintTimer;
let restoreHint = true;

function position(element, x, y) {
  const { offsetWidth, offsetHeight } = element;
  element.style.left = clamp(x, 4, shell.clientWidth - offsetWidth - 4) + "px";
  element.style.top = clamp(y, 4, shell.clientHeight - offsetHeight - 4) + "px";
}

export function closePopover(returnFocus = true) {
  if (!floating) return false;
  floating.hidden = true;
  dismissFloating?.();
  if (returnFocus) floatingAnchor?.focus({ preventScroll: true });
  floating = floatingAnchor = dismissFloating = undefined;
  return true;
}

function openPopover(element, anchor, x, y, onClose) {
  closePopover(false);
  hideHint();
  floating = element;
  floatingAnchor = anchor;
  dismissFloating = onClose;
  element.hidden = false;
  position(element, x, y);
}

export function isPopoverOpen(element) {
  return floating === element;
}

export function openMenu(x, y, anchor) {
  openPopover(settings, anchor, x, y);
  settings.querySelector("button:not(:disabled)").focus({ preventScroll: true });
}

export function openPhrases(anchor, x, y) {
  if (floating === phrasePanel) {
    closePopover();
    return;
  }
  $("phrases").setAttribute("aria-expanded", "true");
  openPopover(phrasePanel, anchor, x, y, () => $("phrases").setAttribute("aria-expanded", "false"));
  phrasePanel.querySelector("button:not(:disabled)")?.focus({ preventScroll: true });
  if (!phrasePanel.contains(document.activeElement)) {
    phrasePanel.tabIndex = -1;
    phrasePanel.focus({ preventScroll: true });
  }
}

export function openOptions(trigger, items, selected, onSelect) {
  if (floating === options) {
    closePopover();
    return;
  }
  const rect = trigger.getBoundingClientRect();
  const voice = trigger.id === "voice";
  options.setAttribute("aria-labelledby", voice ? "voice-label" : "port-label");
  options.style.width = rect.width + "px";
  options.style.maxHeight = (voice ? 242 : shell.clientHeight - rect.bottom - 9) + "px";
  options.replaceChildren(...items.map(({ id, label }) => {
    const button = document.createElement("button");
    button.textContent = label;
    button.setAttribute("role", "option");
    button.setAttribute("aria-selected", id === selected);
    button.tabIndex = -1;
    button.onclick = () => {
      closePopover();
      onSelect(id);
    };
    return button;
  }));
  openPopover(options, trigger, rect.left, rect.bottom + 4, () => trigger.setAttribute("aria-expanded", "false"));
  trigger.setAttribute("aria-expanded", "true");
  const active = options.querySelector('[aria-selected="true"]') ?? options.firstElementChild;
  active?.focus();
}

export function showDrawer(panel, anchor, focus) {
  closePopover(false);
  hideHint();
  drawer = panel;
  drawerAnchor = anchor;
  drawer.inert = false;
  drawer.classList.add("open");
  shade.classList.add("open");
  workspace.inert = true;
  focus.focus({ preventScroll: true });
}

export function closeDrawer() {
  if (!drawer) return false;
  closePopover(false);
  hideHint();
  drawer.inert = true;
  drawer.classList.remove("open");
  shade.classList.remove("open");
  workspace.inert = false;
  drawerAnchor?.focus({ preventScroll: true });
  if (document.activeElement !== drawerAnchor) $("text").focus({ preventScroll: true });
  drawer = drawerAnchor = undefined;
  return true;
}

export const activeDrawer = () => drawer;

function hideHint() {
  clearTimeout(hintTimer);
  hintAnchor?.removeAttribute("aria-describedby");
  hintAnchor = undefined;
  hint.classList.remove("visible");
}

function showHint(anchor) {
  if (hintAnchor === anchor || floating || anchor?.matches(":disabled")) return;
  hideHint();
  if (!anchor) return;
  hintAnchor = anchor;
  hintTimer = setTimeout(() => {
    const rect = anchor.getBoundingClientRect();
    hint.textContent = anchor.dataset.hint;
    const top = rect.bottom + 24 > shell.clientHeight ? rect.top - 24 : rect.bottom + 4;
    position(hint, rect.x + (rect.width - hint.offsetWidth) / 2, top);
    hint.classList.add("visible");
    anchor.setAttribute("aria-describedby", "hint");
  }, 300);
}

export function updateHint(anchor) {
  if (hintAnchor === anchor && hint.classList.contains("visible")) {
    hint.textContent = anchor.dataset.hint;
    position(hint, hint.offsetLeft, hint.offsetTop);
  }
}

function menuNavigation(event) {
  const buttons = [...floating.querySelectorAll("button:not(:disabled)")];
  const current = buttons.indexOf(document.activeElement);
  let index;
  if (event.key === "Home") index = 0;
  else if (event.key === "End") index = buttons.length - 1;
  else if (event.key === "ArrowDown") index = (current + 1) % buttons.length;
  else if (event.key === "ArrowUp") index = (current - 1 + buttons.length) % buttons.length;
  else return;
  event.preventDefault();
  buttons[index]?.focus();
}

export function handleOverlayKey(event) {
  if (event.key === "Escape") return closePopover() || closeDrawer();
  if (floating === settings || floating === options) {
    if (event.key === "Tab") {
      closePopover();
      return Boolean(drawer);
    }
    menuNavigation(event);
    return true;
  }
  const scope = floating ?? drawer;
  if (!scope) return false;
  if (event.key === "Tab") {
    const stops = [...scope.querySelectorAll('button:not(:disabled), [tabindex="0"]')];
    const index = stops.indexOf(document.activeElement);
    if (event.shiftKey && index <= 0) {
      stops.at(-1)?.focus();
      event.preventDefault();
    } else if (!event.shiftKey && (index === -1 || index === stops.length - 1)) {
      stops[0]?.focus();
      event.preventDefault();
    }
  }
  return true;
}

shade.onclick = closeDrawer;
document.addEventListener("pointerdown", event => {
  const trigger = floating === options ? floatingAnchor : floating === phrasePanel ? $("phrases") : null;
  if (floating && !floating.contains(event.target) && !trigger?.contains(event.target)) closePopover(false);
  restoreHint = false;
  hideHint();
});
document.addEventListener("pointerover", event => showHint(event.target.closest?.("[data-hint]")));
document.addEventListener("pointerout", event => {
  if (hintAnchor?.contains(event.target) && !hintAnchor.contains(event.relatedTarget)) hideHint();
});
document.addEventListener("keydown", () => { restoreHint = true; }, { capture: true });
document.addEventListener("focusin", event => {
  if (restoreHint && event.target.matches(":focus-visible[data-hint]")) showHint(event.target);
});
document.addEventListener("focusout", event => {
  if (event.target === hintAnchor) hideHint();
});
window.addEventListener("blur", hideHint);
