<script setup>
import { Check, Circle, Monitor, Moon, RefreshCw, Sun, Terminal } from 'lucide-vue-next'
import {
  ContextMenuCheckboxItem, ContextMenuContent, ContextMenuItem, ContextMenuItemIndicator, ContextMenuLabel,
  ContextMenuPortal, ContextMenuRadioGroup, ContextMenuRadioItem, ContextMenuRoot, ContextMenuSeparator, ContextMenuTrigger,
} from 'reka-ui'

defineProps({ state: Object })
const emit = defineEmits(['command', 'frames', 'open'])
const themes = [['light', '浅色', Sun], ['dark', '暗夜松林', Moon], ['system', '跟随系统', Monitor]]
const checks = [
  ['remember_preferred_port', '记住上次串口'],
  ['always_on_top', '窗口置顶'],
  ['show_bluetooth_ports', '显示蓝牙串口'],
]
</script>

<template>
  <ContextMenuRoot @update:open="emit('open', $event)">
    <ContextMenuTrigger as-child><slot /></ContextMenuTrigger>
    <ContextMenuPortal>
      <ContextMenuContent id="settings" class="overlay-surface context-panel" :collision-padding="8">
        <ContextMenuLabel class="menu-label">主题</ContextMenuLabel>
        <ContextMenuRadioGroup :model-value="state.preferences.theme" @update:model-value="emit('command', 'set_theme', $event)">
          <ContextMenuRadioItem v-for="[mode, label, icon] in themes" :key="mode" :value="mode" class="overlay-item menu-theme">
            <component :is="icon" :size="14" />{{ label }}
            <ContextMenuItemIndicator as-child><Circle :size="7" fill="currentColor" class="theme-dot ml-auto" /></ContextMenuItemIndicator>
          </ContextMenuRadioItem>
        </ContextMenuRadioGroup>
        <ContextMenuSeparator class="menu-rule" />
        <ContextMenuCheckboxItem v-for="[key, label] in checks" :key="key" :model-value="state.preferences[key]"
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
