<script setup>
import { nextTick, onUnmounted, ref, useTemplateRef, watch } from 'vue'
import { Check, Copy, Terminal, Trash2, X } from 'lucide-vue-next'
import { DialogClose, DialogContent, DialogDescription, DialogOverlay, DialogPortal, DialogRoot, DialogTitle } from 'reka-ui'
import { clock } from '../composables/useBridge.js'

const props = defineProps({ frames: Object, offset: Number, call: Function })
const emit = defineEmits(['restore'])
const open = defineModel('open')
const result = ref('')
const copiedAll = ref(false)
const list = useTemplateRef('list')
let resetTimer
let copyRequest = 0
watch(() => props.frames, async () => {
  if (!open.value) return
  const el = list.value
  if (el && el.scrollHeight - el.scrollTop - el.clientHeight < 4) {
    await nextTick()
    if (open.value && list.value === el) el.scrollTop = el.scrollHeight
  }
})
watch(open, () => {
  ++copyRequest
  clearTimeout(resetTimer)
  copiedAll.value = false
  result.value = ''
})
onUnmounted(() => clearTimeout(resetTimer))

function timestamp(ms) {
  const date = new Date(props.offset + ms)
  return clock.format(date) + '.' + String(date.getMilliseconds()).padStart(3, '0')
}

async function copy(hex) {
  const request = ++copyRequest
  const all = hex === undefined
  const ok = await (all ? props.call('copy_frame_log') : props.call('copy_frame_hex', hex)).catch(() => false)
  if (request !== copyRequest) return
  showFeedback(ok ? (all ? '已复制全部帧记录' : '已复制该帧十六进制') : '复制失败，请重试', all && ok)
}

function showFeedback(message, all = false) {
  clearTimeout(resetTimer)
  copiedAll.value = all
  result.value = message
  resetTimer = setTimeout(() => {
    copiedAll.value = false
    result.value = ''
  }, 1800)
}

async function clearFrames() {
  const request = ++copyRequest
  const result = await props.call('clear_frame_log')
  if (result !== false && request === copyRequest) showFeedback('已清空帧记录')
}
</script>

<template>
  <DialogRoot v-model:open="open">
    <DialogPortal>
      <DialogOverlay class="drawer-shade" />
      <DialogContent id="frame-drawer" class="drawer frame-drawer" @close-auto-focus="emit('restore', $event)">
        <div class="flex items-center gap-2">
          <DialogTitle class="drawer-title"><Terminal :size="19" />硬件联调帧预览</DialogTitle>
          <span class="drawer-badge frame-count ml-auto">{{ frames.entries.length }} 帧</span>
          <DialogClose class="glass icon-button close-button" aria-label="关闭帧预览"><X :size="14" /></DialogClose>
        </div>
        <DialogDescription class="sr-only">查看实时串口收发帧，点击任意行即可复制十六进制数据。</DialogDescription>
        <div class="frame-body">
          <ol v-if="frames.entries.length" ref="list" class="frame-list fine-scroll" aria-label="收发帧">
            <li v-for="(frame, index) in frames.entries" :key="frame.id ?? index">
              <button class="frame-row" type="button" @click="copy(frame.hex)">
                <span class="frame-direction" :class="frame.direction">{{ frame.direction.toUpperCase() }}</span>
                <time>{{ timestamp(frame.timestamp_ms) }}</time>
                <code :title="frame.hex">{{ frame.hex }}</code>
                <Copy :size="11" class="frame-row-copy" />
                <span class="sr-only">复制此帧</span>
              </button>
            </li>
          </ol>
          <div v-else class="frame-empty">
            <span class="empty-icon"><Terminal :size="19" /></span>
            <strong>暂无收发记录</strong>
            <p>打开串口并执行播报或测试后，收发帧将实时显示在此。</p>
          </div>
        </div>
        <div class="drawer-actions flex justify-end gap-2">
          <button class="glass copy-all" :class="{ 'copy-success': copiedAll }" :disabled="!frames.entries.length"
            @click="copy()"><template v-if="copiedAll">已复制 <Check :size="14" /></template>
            <template v-else><Copy :size="14" />复制全部</template></button>
          <p class="frame-status" :class="{ 'sr-only': copiedAll }" role="status">{{ result }}</p>
          <button class="glass" :disabled="!frames.entries.length" @click="clearFrames"><Trash2 :size="14" />清空</button>
          <DialogClose class="tone teal">关闭</DialogClose>
        </div>
      </DialogContent>
    </DialogPortal>
  </DialogRoot>
</template>
