import { computed, ref, shallowReactive, shallowRef } from 'vue'

export const clock = new Intl.DateTimeFormat('zh-CN', {
  hour: '2-digit', minute: '2-digit', second: '2-digit', hourCycle: 'h23',
})

const windowCommands = new Set(['close_app', 'minimize_window', 'start_window_drag'])
const operationError = '操作未能完成，请稍后重试。'
const speechTimeout = '等待播报确认超时：模块可能仍在合成，请稍候勿重复发送。'

export function voiceName(voices, id) {
  const voice = voices.find(item => item.id === id)
  return voice?.built_in ? voice.label.replace(/^音色 \d+ · /, '') : voice?.label
}

export function useBridge() {
  const rpc = window.saucer?.exposed
  const state = shallowRef()
  const frames = shallowRef({ entries: [] })
  const notice = shallowRef()
  const text = ref('')
  const composing = ref(false)
  const sending = ref(false)
  const levels = shallowReactive({})
  let command = Promise.resolve()
  let queuedText
  let textRequest

  function update(next) {
    document.documentElement.dataset.theme = next.resolved_theme
    state.value = next
    for (const name of Object.keys(levels)) {
      const pending = levels[name]
      if (pending.done && next[name].pending === pending.value) delete levels[name]
    }
  }

  async function connect() {
    const initial = await rpc.get_initial_state()
    queuedText = text.value = initial.text
    window.__YDI_ON_STATE__ = update
    window.__YDI_ON_FRAMES__ = log => { frames.value = log }
    update(initial)
  }

  function enqueue(task) {
    const result = command.then(task)
    command = result.catch(() => {})
    return result
  }

  function reportError(error, message = operationError) {
    console.error(error)
    notice.value = { message, tone: 'error' }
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
    return windowCommands.has(method) ? handle(task) : run(task)
  }

  function syncText() {
    if (queuedText !== text.value) {
      const value = text.value
      queuedText = value
      const request = enqueue(() => rpc.set_text(value))
      textRequest = request
      request.then(() => {
        if (textRequest === request) textRequest = undefined
      }, error => {
        if (textRequest === request) {
          queuedText = undefined
          textRequest = undefined
        }
        reportError(error)
      })
    }
    return textRequest
  }

  function edit(value) {
    text.value = value
    if (!composing.value) syncText()
  }

  const validation = computed(() => {
    const current = state.value
    if (text.value === current?.text) return current
  })
  const canSend = computed(() => !composing.value && !sending.value && state.value?.can_operate
    && Boolean(text.value.trim()) && (validation.value?.can_send ?? true))

  async function send() {
    if (!canSend.value) return
    sending.value = true
    let submitted = false
    try {
      const validationRequest = syncText()
      const accepted = await enqueue(async () => {
        await validationRequest
        submitted = true
        return rpc.send_speech()
      })
      if (accepted !== false) return
      notice.value = { message: operationError, tone: 'error' }
    } catch (error) {
      reportError(error, submitted ? speechTimeout : operationError)
    } finally {
      sending.value = false
    }
    void enqueue(async () => update(await rpc.get_initial_state())).catch(console.error)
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
    connect, run, call, edit, send, setLevel }
}
