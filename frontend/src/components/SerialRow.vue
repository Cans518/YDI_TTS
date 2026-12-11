<script setup>
import { computed } from 'vue'
import { RefreshCw } from 'lucide-vue-next'
import AppSelect from './AppSelect.vue'
import Hint from './Hint.vue'

const props = defineProps({ state: Object, refreshCount: Number })
const emit = defineEmits(['command'])
const open = defineModel('open')
const ports = computed(() => props.state.ports.map(port => ({
  id: port.name,
  label: port.description ? port.name + ' · ' + port.description : port.name,
})))
</script>

<template>
  <div class="serial-row grid items-center gap-2">
    <label for="port">串口</label>
    <AppSelect id="port" v-model:open="open" label="串口" :model-value="state.selected_port"
      :options="ports" placeholder="暂无串口" :disabled="state.connected || state.busy || !ports.length"
      @update:model-value="emit('command', 'select_port', $event)" />
    <Hint text="刷新串口 · F5">
      <button id="refresh" class="glass icon-button rounded-full" aria-label="刷新串口" :disabled="state.busy"
        @click="emit('command', 'refresh_ports')"><RefreshCw :key="refreshCount" :size="15"
          :class="{ 'refresh-spin': refreshCount }" /></button>
    </Hint>
    <button class="tone" :class="state.connected ? 'red' : 'green'" :disabled="!state.connected && !state.can_open"
      @click="emit('command', 'toggle_port')">{{ state.connected ? '关闭串口' : '打开串口' }}</button>
  </div>
</template>
