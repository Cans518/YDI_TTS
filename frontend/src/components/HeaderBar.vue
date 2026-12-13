<script setup>
import { Minus, Pin, X } from 'lucide-vue-next'
import Hint from './Hint.vue'
import { clock } from '../composables/useBridge.js'

defineProps({ state: Object })
const emit = defineEmits(['command'])
const icons = import.meta.env.BASE_URL + 'icons/'
const links = [
  ['哔哩哔哩视频介绍', 'bilibili.svg', 'https://b23.tv/CDQRwvy'],
  ['淘宝官方店铺', 'taobao.svg', 'https://e.tb.cn/h.jRnbds15GKTB5Bl?tk=wADl61XJYpV'],
  ['一点创绘官网', 'ydich.png', 'https://ydich.cn/'],
]

function drag(event) {
  if (event.button === 0 && !event.target.closest('button, #connection'))
    emit('command', 'start_window_drag')
}
</script>

<template>
  <header id="topbar" class="flex items-center gap-2.5" tabindex="-1" @mousedown="drag">
    <h1>长风 TTS 调试工具</h1>
    <div class="brand-links flex items-center gap-1">
      <Hint v-for="[label, icon, url] in links" :key="label" :text="label">
        <button class="glass icon-button" :aria-label="label" @click="emit('command', 'open_external_url', url)">
          <img :src="icons + icon" alt="" width="15" height="15">
        </button>
      </Hint>
    </div>
    <div class="window-controls ml-auto flex items-center gap-1.5">
      <Hint :text="state.last_module_response_ms === null ? state.connection_detail :
        '最近模块响应 · ' + clock.format(state.clock_offset_ms + state.last_module_response_ms)">
        <span id="connection" class="connection" :data-connected="state.connected" tabindex="0">
          <i aria-hidden="true"></i>{{ state.connected ? '已连接' : '未连接' }}
        </span>
      </Hint>
      <Hint :text="state.preferences.always_on_top ? '取消窗口置顶' : '窗口置顶'">
        <button class="glass icon-button micro" aria-label="窗口置顶" :aria-pressed="state.preferences.always_on_top"
          :disabled="!state.app.supports_always_on_top"
          @click="emit('command', 'set_always_on_top', !state.preferences.always_on_top)">
          <Pin :size="14" />
        </button>
      </Hint>
      <Hint text="最小化窗口">
        <button class="glass icon-button micro" aria-label="最小化" @click="emit('command', 'minimize_window')">
          <Minus :size="14" />
        </button>
      </Hint>
      <Hint text="关闭程序">
        <button id="close-app" class="glass icon-button micro close-button" aria-label="关闭程序"
          @click="emit('command', 'close_app')"><X :size="14" /></button>
      </Hint>
    </div>
  </header>
</template>
