<script setup>
import { watch, reactive, useTemplateRef } from 'vue'
import { AudioLines, Check, X } from 'lucide-vue-next'
import {
  DialogClose, DialogContent, DialogDescription, DialogOverlay, DialogPortal, DialogRoot, DialogTitle,
  RadioGroupIndicator, RadioGroupItem, RadioGroupRoot,
} from 'reka-ui'
import ParameterSliderRow from './ParameterSliderRow.vue'

const props = defineProps({ state: Object })
const emit = defineEmits(['apply', 'restore'])
const open = defineModel('open')
const draft = reactive({ ...props.state.confirmed_sound })
const voices = useTemplateRef('voices')
const voiceColumns = 4
let edited = false
watch(open, value => {
  if (value) {
    edited = false
    Object.assign(draft, props.state.confirmed_sound)
  }
}, { flush: 'sync' })
watch(() => props.state.confirmed_sound, sound => {
  if (open.value && !edited) Object.assign(draft, sound)
})
function change(key, value) {
  draft[key] = value
  edited = true
}

function focusVoice(event) {
  const selected = voices.value?.$el.querySelector('[aria-checked="true"]')
  if (selected) {
    event.preventDefault()
    selected.focus({ preventScroll: true })
  }
}

function moveVoice(event) {
  const step = { ArrowLeft: -1, ArrowRight: 1, ArrowUp: -voiceColumns, ArrowDown: voiceColumns }[event.key]
  if (!step || event.altKey || event.ctrlKey || event.metaKey || event.shiftKey) return
  const cards = [...event.currentTarget.querySelectorAll('[role="radio"]')]
  const index = cards.indexOf(event.target)
  if (index < 0) return
  event.preventDefault()
  const builtInCount = voiceColumns * 2
  let next = (index + step + cards.length) % cards.length
  if (Math.abs(step) === voiceColumns) {
    // Built-in tiles stay in the same column. The module voice spans the entire grid.
    next = index === builtInCount ? (step < 0 ? voiceColumns : 0) : (index + voiceColumns) % builtInCount
  }
  cards[next].focus({ preventScroll: true })
  change('voice_id', props.state.voices[next].id)
}
</script>

<template>
  <DialogRoot v-model:open="open">
    <DialogPortal>
      <DialogOverlay class="drawer-shade" />
      <DialogContent id="sound-drawer" class="drawer sound-drawer" @open-auto-focus="focusVoice"
        @close-auto-focus="emit('restore', $event)">
        <div>
          <div class="flex items-center justify-between gap-2">
            <DialogTitle class="drawer-title"><AudioLines :size="19" />音色与音调</DialogTitle>
            <span class="drawer-badge pitch-badge ml-auto">音调 {{ draft.pitch_level + 1 }} / 5</span>
            <DialogClose class="glass icon-button close-button" aria-label="关闭音色与音调"><X :size="14" /></DialogClose>
          </div>
          <DialogDescription class="drawer-description">选择内置音色并微调音调，点击「设置」立即生效。</DialogDescription>
        </div>
        <div class="sound-body">
          <RadioGroupRoot id="voices" ref="voices" class="voice-grid grid grid-cols-4" aria-label="音色" loop
            orientation="horizontal" :model-value="draft.voice_id" @update:model-value="change('voice_id', $event)"
            @keydown.capture="moveVoice">
            <RadioGroupItem v-for="(voice, index) in state.voices" :key="voice.id" :value="voice.id" class="voice-card"
              :class="{ 'module-voice': !voice.built_in }">
              <span v-if="voice.built_in" class="voice-number">0{{ index + 1 }}</span>
              <span>{{ voice.built_in ? voice.label.replace(/^音色 \d+ · /, '').replace(/特殊音色$/, '特殊') : voice.label }}</span>
              <RadioGroupIndicator as-child><Check class="voice-check" :size="12" /></RadioGroupIndicator>
            </RadioGroupItem>
          </RadioGroupRoot>
          <ParameterSliderRow label="音调" :value="draft.pitch_level" show-endpoints
            @change="change('pitch_level', $event)" />
        </div>
        <div class="drawer-actions flex justify-end gap-2">
          <DialogClose class="glass">取消</DialogClose>
          <button class="tone purple" :disabled="!state.can_operate" @click="emit('apply', { ...draft })"><Check :size="14" />设置</button>
        </div>
      </DialogContent>
    </DialogPortal>
  </DialogRoot>
</template>
