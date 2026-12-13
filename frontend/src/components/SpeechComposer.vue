<script setup>
import { computed, useTemplateRef } from 'vue'
import { Loader2, Send, X } from 'lucide-vue-next'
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
const sendLabel = computed(() => props.sending && props.state.send_label === '发送' ? '准备中' : props.state.send_label)
</script>

<template>
  <div class="composer min-w-0">
    <div class="text-well min-w-0" :class="{ invalid }">
      <!-- Leave one excess code unit so native validation can report an oversized paste. -->
      <input id="text" ref="input" type="text" :value="text" maxlength="8193" aria-label="播报文本" :aria-invalid="invalid"
        placeholder="输入要播报的内容，按 Enter 快捷发送…" @input="emit('edit', $event.target.value)"
        @compositionstart="emit('compose', true)" @compositionend="emit('compose', false, $event.target.value)"
        @contextmenu.stop.prevent="open = true" />
      <div class="composer-status flex items-center gap-1.5">
        <button id="voice-badge" class="voice-badge" :disabled="!state.can_operate" aria-haspopup="dialog"
          :aria-label="'当前音色 ' + voice" @click="emit('sound', $event.currentTarget)">♪ {{ voice }}</button>
        <span id="bytes" class="byte-count">{{ validation?.text_error === 'unsupported' ? '不支持字符' :
          (bytes ?? '…') + ' / 500 字节' }}</span>
      </div>
      <div class="composer-tools flex items-center">
        <PhrasesPopover v-model:open="open" :preferences="state.preferences" :text="text"
          :valid="validation?.text_error === 'none'" @fill="emit('fill', $event)"
          @command="(...args) => emit('command', ...args)" @favorite="emit('favorite')" />
        <Hint text="清空当前文本">
          <button class="icon-button composer-button" aria-label="清空文本" :disabled="!text"
            @click="emit('fill', '')"><X :size="15" /></button>
        </Hint>
      </div>
      <button id="send" class="tone blue send" type="button" :disabled="!canSend" @click="emit('send')">
        <Send v-if="sendLabel === '发送'" :size="13" />
        <Loader2 v-else :size="13" class="send-spinner" />{{ sendLabel }}
      </button>
      <div class="byte-meter" aria-hidden="true">
        <div :class="{ near: bytes > 425, invalid }" :style="{ width: invalid ? '100%' : (bytes ?? 0) / 5 + '%' }"></div>
      </div>
    </div>
  </div>
</template>
