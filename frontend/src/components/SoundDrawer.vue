<script setup>
import { watch, reactive } from 'vue'
import { AudioLines } from 'lucide-vue-next'
import { DialogClose, DialogContent, DialogDescription, DialogOverlay, DialogPortal, DialogRoot, DialogTitle } from 'reka-ui'
import AppSelect from './AppSelect.vue'
import ParameterSliderRow from './ParameterSliderRow.vue'

const props = defineProps({ state: Object })
const emit = defineEmits(['apply', 'restore'])
const open = defineModel('open')
const selectOpen = defineModel('selectOpen')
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
</script>

<template>
  <DialogRoot v-model:open="open">
    <DialogPortal>
      <DialogOverlay class="drawer-shade" />
      <DialogContent id="sound-drawer" class="drawer sound-drawer" @close-auto-focus="emit('restore', $event)">
        <div>
          <div class="flex items-center justify-between gap-2">
            <DialogTitle class="drawer-title"><AudioLines :size="19" />音色与音调</DialogTitle>
            <span class="pitch-badge" aria-hidden="true">音调 {{ draft.pitch_level + 1 }} / 5</span>
          </div>
          <DialogDescription class="drawer-description">选择声音与高低，点击设置后一起生效。</DialogDescription>
        </div>
        <div class="drawer-body grid gap-4">
          <div class="drawer-field grid items-center gap-2.5">
            <label for="voice">音色</label>
            <AppSelect id="voice" v-model:open="selectOpen" label="音色" :model-value="draft.voice_id" :options="state.voices"
              @update:model-value="change('voice_id', $event)" />
          </div>
          <ParameterSliderRow label="音调" :value="draft.pitch_level" show-endpoints
            @change="change('pitch_level', $event)" />
        </div>
        <div class="drawer-actions flex justify-end gap-2">
          <DialogClose class="glass">取消</DialogClose>
          <button class="tone purple" :disabled="!state.can_operate" @click="emit('apply', { ...draft })">设置</button>
        </div>
      </DialogContent>
    </DialogPortal>
  </DialogRoot>
</template>
