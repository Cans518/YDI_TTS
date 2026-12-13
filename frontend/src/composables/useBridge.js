import { computed, ref, shallowReactive, shallowRef } from 'vue'

export const clock = new Intl.DateTimeFormat('zh-CN', {
  hour: '2-digit', minute: '2-digit', second: '2-digit', hourCycle: 'h23',
})

const immediateCommands = new Set(['close_app', 'minimize_window', 'start_window_drag', 'set_frame_log_visible'])
const operationError = '操作未能完成，请稍后重试。'
const speechTimeout = '等待播报确认超时：模块可能仍在合成，请稍候勿重复发送。'

async function invokeRpc(exposed, method, args) {
  let timer
  try {
    const response = exposed[method](...args)
    const timeout = new Promise((_, reject) => {
      timer = setTimeout(() => reject(new Error('RPC timed out: ' + method)), 15_000)
    })
    return await Promise.race([response, timeout])
  } finally {
    clearTimeout(timer)
  }
}

export function voiceName(voices, id) {
  const voice = voices.find(item => item.id === id)
  return voice?.built_in ? voice.label.replace(/^音色 \d+ · /, '') : voice?.label
}

export function useBridge() {
  const exposed = window.saucer?.exposed
  const rpc = new Proxy({}, { get: (_, method) => (...args) => invokeRpc(exposed, method, args) })
  const state = shallowRef()
  const frames = shallowRef({ entries: [] })
  const notice = shallowRef()
  const text = ref('')
  const composing = ref(false)
  const sending = ref(false)
  const levels = shallowReactive({})
  let command = Promise.resolve()
  let validatedText
  let textRequest

  function update(next) {
    if (next.resolved_theme !== state.value?.resolved_theme)
      document.documentElement.dataset.theme = next.resolved_theme
    state.value = next
    for (const name of Object.keys(levels)) {
      const pending = levels[name]
      if (pending.done && next[name].pending === pending.value) delete levels[name]
    }
  }

  function updateFrames(log) {
    if (log.revision === undefined || !(log.revision < frames.value.revision))
      frames.value = log
  }

  async function connect() {
    const initial = await rpc.get_initial_state()
    validatedText = text.value = initial.text
    window.__YDI_ON_STATE__ = update
    window.__YDI_ON_FRAMES__ = updateFrames
    update(initial)
  }

  function enqueue(task) {
    const result = command.then(task)
    command = result.catch(() => {})
    return result
  }

  function showNotice(message, tone) {
    if (notice.value?.message !== message || notice.value?.tone !== tone)
      notice.value = { message, tone }
  }

  function reportError(error, message = operationError) {
    console.error(error)
    showNotice(message, 'error')
  }

  async function handle(task) {
    try {
      return await task()
    } catch (error) {
      reportError(error)
      return false
    }
  }

  function run(task) {
    return handle(() => enqueue(task))
  }

  function call(method, ...args) {
    const task = () => rpc[method](...args)
    return immediateCommands.has(method) ? handle(task) : run(task)
  }

  async function flushText(value) {
    if (validatedText === value) return
    validatedText = undefined
    if (await rpc.set_text(value) === false) throw new Error('Text validation request rejected')
    validatedText = value
  }

  function syncText() {
    if (textRequest || composing.value || sending.value || validatedText === text.value) return
    const value = text.value
    textRequest = enqueue(() => flushText(value))
    textRequest.then(() => {
      textRequest = undefined
      syncText()
    }, error => {
      textRequest = undefined
      reportError(error)
      if (value !== text.value) syncText()
    })
  }

  function edit(value) {
    text.value = value
    syncText()
  }

  const validation = computed(() => {
    const current = state.value
    if (text.value === current?.text) return current
  })
  const canSend = computed(() => !composing.value && !sending.value && state.value?.can_operate
    && Boolean(text.value.trim()) && (validation.value?.can_send ?? true))

  async function send() {
    if (!canSend.value) return
    const value = text.value
    sending.value = true
    let submitted = false
    try {
      const accepted = await enqueue(async () => {
        await flushText(value)
        submitted = true
        return rpc.send_speech()
      })
      if (accepted !== false) return
      showNotice(operationError, 'error')
    } catch (error) {
      reportError(error, submitted ? speechTimeout : operationError)
    } finally {
      sending.value = false
      if (value !== text.value) syncText()
    }
    const previousState = state.value
    void rpc.get_initial_state().then(next => {
      if (state.value === previousState) update(next)
    }).catch(console.error)
  }

  function setLevel(name, value) {
    const pending = { value, done: false }
    levels[name] = pending
    return run(async () => {
      try {
        await rpc['set_' + name + '_level'](value)
        pending.done = true
        if (levels[name] === pending && state.value[name].pending === value) delete levels[name]
      } catch (error) {
        if (levels[name] === pending) delete levels[name]
        throw error
      }
    })
  }

  return { rpc, state, frames, notice, text, composing, sending, validation, canSend, levels,
    connect, run, call, edit, send, setLevel, updateFrames, showNotice }
}
