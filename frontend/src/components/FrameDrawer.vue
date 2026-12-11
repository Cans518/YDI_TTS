<script setup>
import { ref, useTemplateRef, watch, nextTick } from 'vue'
import { Copy, Terminal, Trash2 } from 'lucide-vue-next'
import { DialogClose, DialogContent, DialogOverlay, DialogPortal, DialogRoot, DialogTitle } from 'reka-ui'
import { clock } from '../composables/useBridge.js'

const props = defineProps({ frames: Object, offset: Number, call: Function })
const emit = defineEmits(['restore'])
const open = defineModel('open')
const result = ref('')
const list = useTemplateRef('list')
watch(() => props.frames, async () => {
  result.value = ''
  const el = list.value
  if (el && el.scrollHeight - el.scrollTop - el.clientHeight < 4) {
    await nextTick()
    el.scrollTop = el.scrollHeight
  }
})
watch(open, value => { if (value) result.value = '' })

function timestamp(ms) {
  const date = new Date(props.offset + ms)
  return clock.format(date) + '.' + String(date.getMilliseconds()).padStart(3, '0')
}

async function copy() {
  result.value = await props.call('copy_frame_log') ? '已复制收发帧。' : '无法访问剪贴板，请重试。'
}
</script>

<template>
  <DialogRoot v-model:open="open">
    <DialogPortal>
      <DialogOverlay class="drawer-shade" />
      <DialogContent id="frame-drawer" class="drawer frame-drawer" :aria-describedby="undefined"
        @open-auto-focus="event => { event.preventDefault(); $refs.close.$el.focus() }"
        @close-auto-focus="emit('restore', $event)">
        <DialogTitle class="drawer-title"><Terminal :size="19" />硬件联调帧预览</DialogTitle>
        <div class="frame-body">
          <ol ref="list" class="frame-list" aria-label="收发帧" tabindex="0">
            <li v-for="(frame, index) in frames.entries" :key="index">
              <span class="frame-direction" :class="frame.direction">{{ frame.direction.toUpperCase() }}</span>
              <time>{{ timestamp(frame.timestamp_ms) }}</time>
              <code>{{ frame.hex }}</code>
            </li>
          </ol>
          <p v-if="!frames.entries.length" class="frame-empty">暂无收发帧。</p>
        </div>
        <p class="frame-status" role="status">{{ result }}</p>
        <div class="drawer-actions flex justify-end gap-2">
          <button class="glass" :disabled="!frames.entries.length" @click="copy"><Copy :size="14" />复制</button>
          <button class="glass" :disabled="!frames.entries.length" @click="call('clear_frame_log')"><Trash2 :size="14" />清空</button>
          <DialogClose ref="close" class="tone teal">关闭</DialogClose>
        </div>
      </DialogContent>
    </DialogPortal>
  </DialogRoot>
</template>
