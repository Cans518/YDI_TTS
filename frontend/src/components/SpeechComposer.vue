<script setup>
import { computed, useTemplateRef } from 'vue'
import { Send, X } from 'lucide-vue-next'
import { voiceName } from '../composables/useBridge.js'
import Hint from './Hint.vue'
import PhrasesPopover from './PhrasesPopover.vue'

const props = defineProps({ text: String, validation: Object, state: Object, canSend: Boolean, sending: Boolean })
const emit = defineEmits(['edit', 'compose', 'send', 'sound', 'fill', 'command', 'favorite'])
const open = defineModel('phrases')
const input = useTemplateRef('input')
defineExpose({ input })

const invalid = computed(() => ['unsupported', 'too_long'].includes(props.validation?.text_error))
const bytes = computed(() => props.validation?.encoded_bytes)
const voice = computed(() => voiceName(props.state.voices, props.state.confirmed_sound.voice_id))
</script>

<template>
  <div class="composer grid min-w-0 gap-2.5">
    <div class="text-well min-w-0" :class="{ invalid }">
      <textarea id="text" ref="input" :value="text" rows="2" aria-label="播报文本" :aria-invalid="invalid"
        placeholder="请输入要播报的文字…" @input="emit('edit', $event.target.value)"
        @compositionstart="emit('compose', true)" @compositionend="emit('compose', false, $event.target.value)"
        @contextmenu.stop.prevent="open = true" />
      <div class="composer-tools flex items-center gap-2">
        <button id="voice-badge" class="voice-badge" :disabled="!state.can_operate" aria-haspopup="dialog"
          :aria-label="'当前音色 ' + voice" @click="emit('sound', $event.currentTarget)">♪ {{ voice }}</button>
        <span id="bytes" class="byte-count">{{ validation?.text_error === 'unsupported' ? '不支持字符' :
          (bytes ?? '…') + ' / 500 字节' }}</span>
        <PhrasesPopover v-model:open="open" :preferences="state.preferences" :text="text"
          :valid="validation?.text_error === 'none'" @fill="emit('fill', $event)"
          @command="(...args) => emit('command', ...args)" @favorite="emit('favorite')" />
        <Hint text="清空文本">
          <button class="icon-button composer-button" aria-label="清空文本" :disabled="!text"
            @click="emit('fill', '')"><X :size="15" /></button>
        </Hint>
      </div>
      <div class="byte-meter" aria-hidden="true">
        <div :class="{ near: bytes > 425, invalid }" :style="{ width: invalid ? '100%' : (bytes ?? 0) / 5 + '%' }"></div>
      </div>
    </div>
    <button id="send" class="tone blue send" :disabled="!canSend" @click="emit('send')">
      <Send :size="17" />{{ sending && state.send_label === '发送' ? '准备中' : state.send_label }}
    </button>
  </div>
</template>
