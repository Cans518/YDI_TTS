<script setup>
import { computed, toRef, useTemplateRef } from 'vue'
import { CircleAlert, CircleCheck, Info, LoaderCircle } from 'lucide-vue-next'
import { useNoticeCarousel } from '../composables/useNoticeCarousel.js'

const props = defineProps({ notice: Object })
const footer = useTemplateRef('footer')
const line = useTemplateRef('line')
const { index, pages, page, turn, schedule, measure } = useNoticeCarousel(toRef(props, 'notice'), line, footer)
const icons = { busy: LoaderCircle, error: CircleAlert, info: Info, success: CircleCheck }
const announcement = computed(() => props.notice.announcement ?? props.notice.message)
const label = computed(() => page.value.tone === 'busy' ? announcement.value :
  page.value.text + (pages.value.length > 1 ? ' · 点击翻页' : ''))
defineExpose({ measure })

function onKey(event) {
  if (event.key === 'ArrowLeft' || event.key === 'ArrowRight') {
    event.preventDefault()
    turn(event.key === 'ArrowLeft' ? -1 : 1)
  }
}
</script>

<template>
  <footer id="notice" ref="footer" class="notice flex items-center gap-2" :data-tone="page.tone"
    @pointerenter="schedule" @pointerleave="schedule" @focusin="schedule" @focusout="schedule">
    <component :is="icons[page.tone]" :size="14" class="notice-icon shrink-0" />
    <button id="notice-pages" class="notice-pages flex min-w-0 flex-1 items-center gap-2" :aria-label="label"
      :data-paginated="pages.length > 1" @click="turn(1)" @keydown="onKey">
      <span ref="line" class="notice-line flex-1 min-w-0">
        <Transition name="notice-page">
          <span class="notice-page" :key="page.tone === 'busy' ? 'busy' : page.text">{{ page.text }}</span>
        </Transition>
      </span>
      <span class="notice-count" aria-hidden="true">{{ pages.length > 1 ? (index + 1) + '/' + pages.length : '' }}</span>
    </button>
    <span class="credit">一点创绘 · Mzee</span>
    <span id="announce" class="sr-only" aria-live="polite" aria-atomic="true">{{ notice.tone === 'error' ? '' : announcement }}</span>
    <span id="announce-error" class="sr-only" aria-live="assertive" aria-atomic="true">{{ notice.tone === 'error' ? announcement : '' }}</span>
  </footer>
</template>
