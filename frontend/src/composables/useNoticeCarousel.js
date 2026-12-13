import { computed, onMounted, onUnmounted, ref, watch } from 'vue'

const tips = [
  '按回车发送文本 · F5 刷新串口',
  '音量、语速选好档位后点击设置',
  '音色音调一起设置 · 读取配置同步模块参数',
  '拖动标题移动窗口 · Alt+F4 关闭',
]
const segmenter = new Intl.Segmenter('zh-CN', { granularity: 'word' })

function paginate(message, fits) {
  const pages = []
  let line = ''
  for (const { segment } of segmenter.segment(message)) {
    if (fits(line + segment)) {
      line += segment
      continue
    }
    if (line.trim()) pages.push(line.trim())
    line = ''
    for (const character of segment.trimStart()) {
      if (line && !fits(line + character)) {
        pages.push(line)
        line = ''
      }
      line += character
    }
  }
  if (line.trim()) pages.push(line.trim())
  return pages
}

export function useNoticeCarousel(notice, line, footer) {
  const width = ref(0)
  const index = ref(0)
  const canvas = document.createElement('canvas').getContext('2d')
  let timer
  let observer
  const message = computed(() => notice.value.message)
  const tone = computed(() => notice.value.tone)
  const pages = computed(() => {
    const text = message.value
    const currentTone = tone.value
    if (currentTone === 'busy') return [{ text, tone: currentTone }]
    const messages = width.value ? paginate(text, candidate => canvas.measureText(candidate).width <= width.value) : [text]
    return [...messages.map(text => ({ text, tone: currentTone })), ...tips.map(text => ({ text, tone: 'info' }))]
  })
  const page = computed(() => pages.value[index.value] ?? pages.value[0])

  function schedule() {
    clearTimeout(timer)
    if (pages.value.length > 1 && !document.hidden && document.hasFocus()
      && !footer.value?.matches(':hover, :focus-within')) {
      timer = setTimeout(() => turn(1), 4000)
    }
  }

  function turn(step) {
    index.value = (index.value + step + pages.value.length) % pages.value.length
    schedule()
  }

  function measure() {
    if (!line.value) return
    const style = getComputedStyle(line.value)
    canvas.font = style.fontSize + ' ' + style.fontFamily
    width.value = line.value.clientWidth
  }

  watch(pages, () => {
    index.value = 0
    schedule()
  })
  onMounted(() => {
    observer = new ResizeObserver(measure)
    observer.observe(line.value)
    window.addEventListener('focus', schedule)
    window.addEventListener('blur', schedule)
    document.addEventListener('visibilitychange', schedule)
  })
  onUnmounted(() => {
    clearTimeout(timer)
    observer.disconnect()
    window.removeEventListener('focus', schedule)
    window.removeEventListener('blur', schedule)
    document.removeEventListener('visibilitychange', schedule)
  })
  return { index, pages, page, turn, schedule, measure }
}
