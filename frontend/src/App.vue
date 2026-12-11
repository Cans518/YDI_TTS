<script setup>
import { computed, nextTick, onMounted, onUnmounted, ref, useTemplateRef, watch } from 'vue'
import { TooltipProvider } from 'reka-ui'
import { useBridge, voiceName } from './composables/useBridge.js'
import ActionBar from './components/ActionBar.vue'
import AppContextMenu from './components/AppContextMenu.vue'
import FrameDrawer from './components/FrameDrawer.vue'
import HeaderBar from './components/HeaderBar.vue'
import NoticeFooter from './components/NoticeFooter.vue'
import ParameterSliderRow from './components/ParameterSliderRow.vue'
import SerialRow from './components/SerialRow.vue'
import SoundDrawer from './components/SoundDrawer.vue'
import SpeechComposer from './components/SpeechComposer.vue'
import { runSmoke, verifyLayout } from './verify.js'

defineProps({ startupError: Object })
const bridge = useBridge()
const { rpc, state, frames, notice, text, composing, sending, validation, canSend, levels, call, edit, send, setLevel } = bridge
const composer = useTemplateRef('composer')
const footer = useTemplateRef('footer')
const drawer = ref('')
const drawerClosing = ref(false)
const phrases = ref(false)
const portSelect = ref(false)
const voiceSelect = ref(false)
const menu = ref(false)
let drawerAnchor
const drawerActive = computed(() => Boolean(drawer.value) || drawerClosing.value)
const soundOpen = computed({ get: () => drawer.value === 'sound', set: value => { if (!value) closeDrawer() } })
const frameOpen = computed({ get: () => drawer.value === 'frames', set: value => { if (!value) closeDrawer() } })
const parameters = [['volume', '音量', 'purple'], ['speed', '语速', 'teal']]

const activeNotice = computed(() => {
  const { preferences_error, speech_wait, hotplug_notice, tone, connected, notice: message, confirmed, voices } = state.value
  if (preferences_error) return { message: preferences_error, tone: 'error' }
  if (speech_wait) {
    const { elapsed_ms, budget_ms } = speech_wait
    return { message: '等待确认 · ' + Math.floor(elapsed_ms / 1000) + ' / ' + Math.ceil(budget_ms / 1000) + ' 秒',
      tone: 'busy', announcement: '等待模块确认' }
  }
  if (notice.value) return notice.value
  if (hotplug_notice && tone === 'info' && !connected) return { message: hotplug_notice, tone }
  if (tone === 'success' && message === '配置已读取。') {
    const { volume, speed, pitch, voice_id } = confirmed
    const voice = voiceName(voices, voice_id)
    return { message: '已读取 · 音量 ' + volume + ' · 语速 ' + speed + ' · 音调 ' + pitch + ' · ' + voice, tone }
  }
  return { message, tone }
})
watch(() => state.value?.notice, () => { notice.value = undefined })
watch(() => state.value?.focus_text_request, (next, previous) => {
  if (previous !== undefined && next !== previous && !drawerActive.value && !document.activeElement?.closest('[role="dialog"]'))
    composer.value?.input.focus({ preventScroll: true })
}, { flush: 'post' })

function focusText(select = false) {
  const input = composer.value?.input
  input?.focus({ preventScroll: true })
  if (select) input?.select()
}

async function fill(value) {
  const singleLine = value.replace(/\r\n?|\n/g, ' ')
  edit(singleLine)
  await nextTick()
  focusText()
  composer.value.input.setSelectionRange(singleLine.length, singleLine.length)
}

function compose(active, value) {
  composing.value = active
  if (!active) edit(value)
}

function command(method, ...args) {
  if (method === 'start_window_drag') {
    // Start the native drag while the left button is still down.
    rpc.start_window_drag().catch(console.error)
    return
  }
  return call(method, ...args)
}

function favorite() {
  const value = text.value
  focusText()
  bridge.run(async () => {
    if (await rpc.add_quick_phrase(value)) notice.value = { message: '已收藏当前文本。', tone: 'success' }
  })
}

function openSound(anchor) {
  if (!drawerActive.value) {
    drawerAnchor = anchor
    drawer.value = 'sound'
  }
}

function openFrames() {
  if (drawerActive.value) return
  drawerAnchor = null
  drawer.value = 'frames'
  return bridge.run(async () => { frames.value = await rpc.get_frame_log() })
}

function closeDrawer() {
  drawerClosing.value = true
  drawer.value = ''
}

async function restoreDrawerFocus(event) {
  event.preventDefault()
  drawerClosing.value = false
  await nextTick()
  if (drawerActive.value) return
  if (drawerAnchor?.isConnected && !drawerAnchor.disabled) drawerAnchor.focus({ preventScroll: true })
  else focusText()
  drawerAnchor = undefined
}

function applySound({ voice_id, pitch_level }) {
  closeDrawer()
  bridge.run(async () => {
    if (await rpc.set_sound_selection(voice_id, pitch_level)) await rpc.apply_sound()
  })
}

function showMenu(target, x, y) {
  target.dispatchEvent(new MouseEvent('contextmenu', { bubbles: true, cancelable: true, clientX: x, clientY: y }))
}

function onKey(event) {
  if (event.isComposing || composing.value || event.keyCode === 229 || !state.value) return
  if (event.key === 'F5') {
    event.preventDefault()
    if (!event.repeat && !state.value.busy) call('refresh_ports')
    return
  }
  if (drawerActive.value || phrases.value || portSelect.value || voiceSelect.value || menu.value || event.defaultPrevented) return
  const input = composer.value.input
  if (event.ctrlKey && event.key.toLowerCase() === 'l') {
    event.preventDefault()
    focusText(true)
  } else if (event.key === 'Enter' && (event.ctrlKey || event.target === input)) {
    event.preventDefault()
    if (!event.repeat) send()
  } else if (event.key === 'ContextMenu' || (event.shiftKey && event.key === 'F10')) {
    event.preventDefault()
    if (event.target === input) {
      phrases.value = true
    } else {
      const bounds = event.target.getBoundingClientRect?.() ?? { left: 20, bottom: 36 }
      showMenu(document.getElementById('topbar'), bounds.left, bounds.bottom)
    }
  }
}

async function loadMedia() {
  const background = new Image()
  background.src = import.meta.env.BASE_URL + 'images/background.webp'
  const [, font] = await Promise.all([background.decode(), document.fonts.load('16px WenKai', '长风 TTS'),
    ...Array.from(document.querySelectorAll('.brand-links img'), image => image.decode())])
  await document.fonts.ready
  if (!font.length || !background.naturalWidth) throw new Error('嵌入资源加载失败')
}

onMounted(async () => {
  document.addEventListener('keydown', onKey)
  await bridge.connect()
  await nextTick()
  await loadMedia()
  await footer.value.measure()
  const demo = state.value.app.demo_state
  if (demo.endsWith('sound-drawer')) openSound(document.getElementById('sound'))
  if (demo === 'frame-drawer') await openFrames()
  if (demo === 'context-menu') showMenu(document.getElementById('topbar'), 350, 32)
  await nextTick()
  if (state.value.app.smoke_test) await runSmoke({ bridge, showMenu, notice })
  if (state.value.app.verify_layout) verifyLayout()
  await rpc.ui_ready()
})
onUnmounted(() => document.removeEventListener('keydown', onKey))
</script>

<template>
  <TooltipProvider :delay-duration="340" disable-hoverable-content>
    <AppContextMenu v-if="state" :state="state" @command="command" @frames="openFrames" @open="menu = $event">
      <main id="shell">
        <div id="workspace" :inert="drawerActive">
          <HeaderBar :state="state" @command="command" />
          <section id="panel" aria-label="串口与播报" @contextmenu.stop.prevent>
            <SerialRow v-model:open="portSelect" :state="state" @command="command" />
            <SpeechComposer ref="composer" v-model:phrases="phrases" :state="state" :text="text" :validation="validation"
              :can-send="canSend" :sending="sending" @edit="edit" @compose="compose" @send="send" @sound="openSound"
              @fill="fill" @command="command" @favorite="favorite" />
            <ParameterSliderRow v-for="[name, label, tone] in parameters" :key="name" :label="label" :tone="tone"
              :value="levels[name]?.value ?? state[name].pending" :badge="levels[name] ? 'none' : state[name].badge"
              :disabled="!state.can_operate" @change="setLevel(name, $event)" @apply="call('apply_' + name)" />
          </section>
          <ActionBar :operable="state.can_operate" :reading="state.operation === 'read_configuration'"
            @command="command" @sound="openSound" @contextmenu.stop.prevent />
          <NoticeFooter ref="footer" :notice="activeNotice" @contextmenu.stop.prevent />
        </div>
      </main>
    </AppContextMenu>
    <template v-if="state">
      <SoundDrawer v-model:open="soundOpen" v-model:select-open="voiceSelect" :state="state" @apply="applySound"
        @restore="restoreDrawerFocus" />
      <FrameDrawer v-model:open="frameOpen" :frames="frames" :offset="state.clock_offset_ms" :call="call"
        @restore="restoreDrawerFocus" />
    </template>
    <p v-if="startupError.value" class="startup-error" role="alert">{{ startupError.value }}</p>
  </TooltipProvider>
</template>
