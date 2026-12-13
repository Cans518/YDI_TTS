import assert from 'node:assert/strict'
import { createRequire } from 'node:module'
import { test } from 'node:test'
import { useBridge } from '../frontend/src/composables/useBridge.js'

const require = createRequire(new URL('../frontend/package.json', import.meta.url))
const { createRenderer, h } = require('vue')
const initial = { text: '播报', resolved_theme: 'light', can_operate: true, can_send: true }
let instance = 0

async function setup(t, exposed) {
  const requests = []
  const timers = new Map()
  let nextTimer = 0
  const previous = { document: globalThis.document, window: globalThis.window, matchMedia: globalThis.matchMedia }
  t.after(() => Object.assign(globalThis, previous))
  t.mock.method(globalThis, 'setTimeout', (callback, delay) => {
    timers.set(++nextTimer, { callback, delay })
    return nextTimer
  })
  t.mock.method(globalThis, 'clearTimeout', id => timers.delete(id))
  t.mock.method(console, 'error', () => {})
  const media = { matches: false }
  globalThis.matchMedia = () => media
  globalThis.document = { documentElement: { dataset: {} } }
  const channel = { postMessage: message => requests.push(JSON.parse(message)) }
  globalThis.window = exposed ? { saucer: { exposed } } : { webkit: { messageHandlers: { ydi: channel } } }
  await import('../frontend/src/native.js?test=' + ++instance)
  return { requests, timers, channel, media, rpc: window.saucer.exposed }
}

async function connect(bridge, requests) {
  const connection = bridge.connect()
  window.ydiReply(requests.at(-1).id, initial)
  await connection
}

test('native reply, rejection, and post failure release their timers', async t => {
  const { requests, timers, channel, media, rpc } = await setup(t)
  const accepted = rpc.get_initial_state()
  assert.equal(timers.size, 1)
  window.ydiReply(requests.at(-1).id, initial)
  assert.deepEqual(await accepted, initial)
  assert.equal(timers.size, 0)

  const rejected = rpc.set_theme('dark')
  const { id } = requests.at(-1)
  window.ydiReject(id, 'Malformed RPC request')
  window.ydiReply(id, true)
  await assert.rejects(rejected, /Malformed RPC request/)
  assert.equal(timers.size, 0)

  channel.postMessage = () => { throw new Error('WebView unavailable') }
  await assert.rejects(rpc.set_theme('dark'), /WebView unavailable/)
  await media.onchange()
  assert.equal(timers.size, 0)
})

test('speech timeout releases sending during exactly one state sync', async t => {
  const { requests, timers } = await setup(t)
  const bridge = useBridge()
  await connect(bridge, requests)
  const sent = bridge.send()
  await new Promise(setImmediate)
  assert.equal(bridge.sending.value, true)
  assert.deepEqual(requests.map(request => request.method), ['get_initial_state', 'send_speech'])
  const [timeout] = timers.values()
  assert.equal(timeout.delay, 15000)
  const expired = requests.at(-1).id
  timeout.callback()
  await sent
  assert.equal(bridge.sending.value, false)
  assert.equal(bridge.notice.value.tone, 'error')
  assert.deepEqual(requests.map(request => request.method), ['get_initial_state', 'send_speech', 'get_initial_state'])
  window.ydiReply(expired, true)
  window.ydiReply(requests.at(-1).id, { ...initial, can_operate: false })
  await new Promise(setImmediate)
  assert.equal(bridge.state.value.can_operate, false)
  assert.equal(timers.size, 0)
})

test('Windows speech timeout releases sending and the command queue', async t => {
  let syncs = 0
  let sends = 0
  let finishSync
  const { timers } = await setup(t, {
    get_initial_state() {
      if (++syncs === 1) return Promise.resolve(initial)
      return new Promise(resolve => { finishSync = resolve })
    },
    send_speech() {
      ++sends
      return new Promise(() => {})
    },
    apply_volume: () => Promise.resolve(true),
  })
  const bridge = useBridge()
  await bridge.connect()
  const sent = bridge.send()
  await new Promise(setImmediate)
  assert.equal(bridge.sending.value, true)
  assert.equal(timers.size, 1)
  const [timeout] = timers.values()
  assert.equal(timeout.delay, 15000)
  const next = bridge.call('apply_volume')
  timeout.callback()
  await sent
  assert.equal(bridge.sending.value, false)
  assert.equal(bridge.notice.value.tone, 'error')
  assert.equal(await next, true)
  assert.equal(syncs, 2)
  assert.equal(sends, 1)
  const pushed = { ...initial, can_operate: false }
  window.__YDI_ON_STATE__(pushed)
  finishSync(initial)
  await new Promise(setImmediate)
  assert.equal(bridge.state.value, pushed)
  assert.equal(timers.size, 0)
})

test('window commands run while an ordinary RPC is outstanding', async t => {
  const { requests, timers } = await setup(t)
  const bridge = useBridge()
  const blocked = bridge.call('apply_volume')
  await new Promise(setImmediate)
  const queued = bridge.call('apply_speed')
  const immediate = ['close_app', 'minimize_window', 'start_window_drag'].map(method => bridge.call(method))
  assert.deepEqual(requests.map(request => request.method),
    ['apply_volume', 'close_app', 'minimize_window', 'start_window_drag'])
  for (const { id } of requests.slice(1)) window.ydiReply(id, true)
  assert.deepEqual(await Promise.all(immediate), [true, true, true])
  window.ydiReject(requests[0].id, 'device failure')
  assert.equal(await blocked, false)
  assert.equal(requests.at(-1).method, 'apply_speed')
  window.ydiReply(requests.at(-1).id, true)
  assert.equal(await queued, true)
  assert.equal(timers.size, 0)
})

test('runtime rejection stays inside the bridge when Vue handles the event', async t => {
  const { requests } = await setup(t)
  const bridge = useBridge()
  const renderer = createRenderer({
    createComment: () => ({}),
    parentNode: () => null,
    insert: () => {},
  })
  let interact
  const child = {
    emits: ['command'],
    setup(_, { emit }) {
      interact = () => emit('command')
      return () => null
    },
  }
  const app = renderer.createApp({ render: () => h(child, { onCommand: () => bridge.call('refresh_ports') }) })
  const errors = []
  app.config.errorHandler = error => errors.push(error)
  app.mount({})
  interact()
  await new Promise(setImmediate)
  window.ydiReject(requests.at(-1).id, 'port scan failed')
  await new Promise(setImmediate)
  assert.equal(bridge.notice.value.tone, 'error')
  assert.deepEqual(errors, [])
  assert.equal(requests.length, 1)
})

test('500 editor updates flush the latest text before speech', async t => {
  const { requests, timers } = await setup(t)
  const bridge = useBridge()
  await connect(bridge, requests)
  bridge.edit('输入 1')
  await new Promise(setImmediate)
  assert.equal(requests.at(-1).text, '输入 1')
  for (let index = 2; index <= 500; ++index) bridge.edit('输入 ' + index)
  const sent = bridge.send()
  assert.equal(requests.length, 2)
  window.ydiReply(requests.at(-1).id, true)
  await new Promise(setImmediate)
  assert.equal(requests.at(-1).method, 'set_text')
  assert.equal(requests.at(-1).text, '输入 500')
  assert.equal(bridge.sending.value, true)
  window.ydiReply(requests.at(-1).id, true)
  await new Promise(setImmediate)
  assert.equal(requests.at(-1).method, 'send_speech')
  const edits = requests.filter(request => request.method === 'set_text')
  assert.equal(edits.length, 2)
  assert.equal(edits.at(-1).text, '输入 500')
  window.ydiReply(requests.at(-1).id, true)
  await sent
  assert.equal(bridge.sending.value, false)
  assert.equal(timers.size, 0)
  t.diagnostic('500 edits produced 2 set_text RPCs')
})
