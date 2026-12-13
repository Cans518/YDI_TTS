import { computed, ref, shallowReactive, shallowRef } from 'vue'

export const clock = new Intl.DateTimeFormat('zh-CN', {
  hour: '2-digit', minute: '2-digit', second: '2-digit', hourCycle: 'h23',
})

export function voiceName(voices, id) {
  const voice = voices.find(item => item.id === id)
  return voice?.built_in ? voice.label.replace(/^音色 \d+ · /, '') : voice?.label
}

export function useBridge() {
  const rpc = window.saucer.exposed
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

  function run(task) {
    const result = command.then(task)
    command = result.catch(error => {
      console.error(error)
      notice.value = { message: '操作未能完成，请稍后重试。', tone: 'error' }
    })
    return result
  }

  function call(method, ...args) {
    return run(() => rpc[method](...args))
  }

  function syncText() {
    if (queuedText !== text.value) {
      const value = text.value
      queuedText = value
      const request = call('set_text', value)
      textRequest = request
      request.then(() => {
        if (textRequest === request) textRequest = undefined
      }, () => {
        if (textRequest === request) {
          queuedText = undefined
          textRequest = undefined
        }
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

  function send() {
    if (!canSend.value) return
    sending.value = true
    const validationRequest = syncText()
    run(async () => {
      await validationRequest
      await rpc.send_speech()
    }).then(() => { sending.value = false }, () => { sending.value = false })
  }

  function setLevel(name, value) {
    const pending = { value, done: false }
    levels[name] = pending
    call('set_' + name + '_level', value).then(() => {
      pending.done = true
      if (levels[name] === pending && state.value[name].pending === value) delete levels[name]
    }, () => {
      if (levels[name] === pending) delete levels[name]
    })
  }

  return { rpc, state, frames, notice, text, composing, sending, validation, canSend, levels,
    connect, run, call, edit, send, setLevel }
}
