<script setup>
import { Check, Monitor, Moon, RefreshCw, Sun, Terminal } from 'lucide-vue-next'
import {
  ContextMenuCheckboxItem, ContextMenuContent, ContextMenuItem, ContextMenuItemIndicator,
  ContextMenuPortal, ContextMenuRadioGroup, ContextMenuRadioItem, ContextMenuRoot, ContextMenuSeparator, ContextMenuTrigger,
} from 'reka-ui'

defineProps({ state: Object })
const emit = defineEmits(['command', 'frames', 'open'])
const themes = [['light', '浅色', Sun], ['dark', '暗夜', Moon], ['system', '系统', Monitor]]
const checks = [
  ['remember_preferred_port', '记住上次串口'],
  ['always_on_top', '窗口置顶'],
  ['show_bluetooth_ports', '显示蓝牙串口'],
]

function moveTheme(event) {
  if (event.key !== 'ArrowLeft' && event.key !== 'ArrowRight') return
  const items = [...event.currentTarget.querySelectorAll('[role="menuitemradio"]')]
  const step = event.key === 'ArrowRight' ? 1 : -1
  const next = (items.indexOf(event.target) + step + items.length) % items.length
  event.preventDefault()
  items[next].focus({ preventScroll: true })
}
</script>

<template>
  <ContextMenuRoot @update:open="emit('open', $event)">
    <ContextMenuTrigger as-child><slot /></ContextMenuTrigger>
    <ContextMenuPortal>
      <ContextMenuContent id="settings" class="overlay-surface context-panel" :collision-padding="8" prioritize-position>
        <ContextMenuRadioGroup class="menu-themes" aria-label="主题" :model-value="state.preferences.theme"
          @update:model-value="emit('command', 'set_theme', $event)" @keydown="moveTheme">
          <ContextMenuRadioItem v-for="[mode, label, icon] in themes" :key="mode" :value="mode" class="overlay-item menu-theme">
            <component :is="icon" :size="14" />{{ label }}
          </ContextMenuRadioItem>
        </ContextMenuRadioGroup>
        <ContextMenuSeparator class="menu-rule" />
        <ContextMenuCheckboxItem v-for="[key, label] in checks" :key="key" :model-value="state.preferences[key]"
          :disabled="key === 'always_on_top' && !state.app.supports_always_on_top"
          class="overlay-item menu-check" @update:model-value="emit('command', 'set_' + key, $event)">
          <span class="menu-box" aria-hidden="true">
            <ContextMenuItemIndicator as-child><Check :size="11" :stroke-width="2.5" /></ContextMenuItemIndicator>
          </span>
          {{ label }}
        </ContextMenuCheckboxItem>
        <ContextMenuSeparator class="menu-rule" />
        <ContextMenuItem class="overlay-item" @select="emit('frames')"><Terminal :size="14" />硬件联调帧预览</ContextMenuItem>
        <ContextMenuItem class="overlay-item" :disabled="state.busy" @select="emit('command', 'refresh_ports')">
          <RefreshCw :size="14" />刷新串口 <kbd class="ml-auto">F5</kbd>
        </ContextMenuItem>
      </ContextMenuContent>
    </ContextMenuPortal>
  </ContextMenuRoot>
</template>
