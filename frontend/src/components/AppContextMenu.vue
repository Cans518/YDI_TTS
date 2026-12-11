<script setup>
import { Check, Circle, RefreshCw, Terminal } from 'lucide-vue-next'
import {
  ContextMenuCheckboxItem, ContextMenuContent, ContextMenuItem, ContextMenuItemIndicator, ContextMenuLabel,
  ContextMenuPortal, ContextMenuRadioGroup, ContextMenuRadioItem, ContextMenuRoot, ContextMenuSeparator, ContextMenuTrigger,
} from 'reka-ui'

defineProps({ state: Object })
const emit = defineEmits(['command', 'frames', 'open'])
const themes = [['light', '浅色（原版）'], ['dark', '暗夜松林'], ['system', '跟随系统']]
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
          <ContextMenuRadioItem v-for="[mode, label] in themes" :key="mode" :value="mode" class="overlay-item menu-option">
            <ContextMenuItemIndicator as-child><Circle :size="8" fill="currentColor" /></ContextMenuItemIndicator>
            {{ label }}
          </ContextMenuRadioItem>
        </ContextMenuRadioGroup>
        <ContextMenuSeparator class="menu-rule" />
        <ContextMenuCheckboxItem v-for="[key, label] in checks" :key="key" :model-value="state.preferences[key]"
          class="overlay-item menu-option" @update:model-value="emit('command', 'set_' + key, $event)">
          <ContextMenuItemIndicator as-child><Check :size="14" /></ContextMenuItemIndicator>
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
