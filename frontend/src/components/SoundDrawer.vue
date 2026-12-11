<script setup>
import { watch, reactive } from 'vue'
import { AudioLines, Check, X } from 'lucide-vue-next'
import {
  DialogClose, DialogContent, DialogDescription, DialogOverlay, DialogPortal, DialogRoot, DialogTitle,
  RadioGroupIndicator, RadioGroupItem, RadioGroupRoot,
} from 'reka-ui'
import ParameterSliderRow from './ParameterSliderRow.vue'

const props = defineProps({ state: Object })
const emit = defineEmits(['apply', 'restore'])
const open = defineModel('open')
const draft = reactive({ voice_id: 0, pitch_level: 0 })
let edited = false
watch(open, value => {
  if (value) {
    edited = false
    Object.assign(draft, props.state.confirmed_sound)
  }
})
watch(() => props.state.confirmed_sound, sound => {
  if (open.value && !edited) Object.assign(draft, sound)
})
function change(key, value) {
  draft[key] = value
  edited = true
}

function focusVoice(event) {
  const selected = document.querySelector('#voices [aria-checked="true"]')
  if (selected) {
    event.preventDefault()
    selected.focus({ preventScroll: true })
  }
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
          <DialogDescription class="drawer-description">选择音色和音调，点击设置后一起生效。</DialogDescription>
        </div>
        <div class="sound-body">
          <RadioGroupRoot id="voices" class="voice-grid grid grid-cols-2" aria-label="音色" loop
            :model-value="draft.voice_id" @update:model-value="change('voice_id', $event)">
            <RadioGroupItem v-for="voice in state.voices" :key="voice.id" :value="voice.id" class="voice-card"
              :class="{ 'module-voice': !voice.built_in }">
              <span>{{ voice.built_in ? voice.label.replace(/^音色 /, '').replace(/特殊音色$/, '特殊') : voice.label }}</span>
              <RadioGroupIndicator as-child><Check :size="13" /></RadioGroupIndicator>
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
