<script setup>
import { Activity, AudioLines, ClipboardList } from 'lucide-vue-next'

defineProps({ operable: Boolean, reading: Boolean })
const emit = defineEmits(['command', 'sound'])
</script>

<template>
  <nav class="action-bar grid grid-cols-3 gap-2" aria-label="硬件操作">
    <button class="tone amber" :disabled="!operable" @click="emit('command', 'test_connection')">
      <Activity :size="13" />测试连接
    </button>
    <button id="sound" class="tone purple" :disabled="!operable" aria-haspopup="dialog"
      @click="emit('sound', $event.currentTarget)"><AudioLines :size="13" />音色音调</button>
    <button class="tone teal" :disabled="!operable" @click="emit('command', 'read_configuration')">
      <ClipboardList :size="13" />{{ reading ? '读取中' : '读取配置' }}
    </button>
  </nav>
</template>
