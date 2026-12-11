import { nextTick } from 'vue'

const element = id => document.getElementById(id)
const check = (condition, message) => { if (!condition) throw new Error(message) }
const bounds = node => node.getBoundingClientRect()
const inViewport = node => {
  if (!node) return false
  const { left, top, right, bottom } = bounds(node)
  return left >= 0 && top >= 0 && right <= innerWidth && bottom <= innerHeight
}

function key(target, value, options) {
  return target.dispatchEvent(new KeyboardEvent('keydown', { key: value, bubbles: true, cancelable: true, ...options }))
}

async function waitFor(condition, message) {
  for (let attempt = 0; attempt < 100; attempt++) {
    if (condition()) return
    await new Promise(resolve => setTimeout(resolve, 16))
  }
  throw new Error(message)
}

export function verifyLayout() {
  const root = document.documentElement
  const top = element('topbar')
  const items = [...top.querySelectorAll('h1, .brand-links, .connection, .micro')]
  check(innerWidth === 500 && innerHeight === 292 && root.scrollWidth <= root.clientWidth
    && root.scrollHeight <= root.clientHeight, '固定窗口布局验证失败')
  const controls = [...top.querySelectorAll('.micro')]
  check(controls.length === 3 && controls[2] === element('close-app')
    && controls.every(control => bounds(control).width === 24 && bounds(control).height === 24)
    && items.every((item, i) => inViewport(item)
    && (!i || bounds(item).left >= bounds(items[i - 1]).right)), '顶栏布局验证失败')
  const actions = [...root.querySelectorAll('.action-bar > button')]
  check(actions.length === 3 && /^测试连接\/音色音调\/(读取配置|读取中)$/.test(actions.map(button => button.textContent.trim()).join('/'))
    && actions.every(button => Math.abs(bounds(button).width - bounds(actions[0]).width) < 1), '底部操作栏布局验证失败')
  const rows = [...document.querySelectorAll('#panel > *, .action-bar, #notice')]
  check(rows.every((row, i) => inViewport(row) && row.scrollWidth <= row.clientWidth
    && (!i || bounds(row).top >= bounds(rows[i - 1]).bottom)), '主界面行布局验证失败')

  const composer = root.querySelector('.composer')
  const well = composer.querySelector('.text-well')
  const input = element('text')
  const send = element('send')
  const phrases = element('phrases')
  const meter = well.querySelector('.byte-meter')
  const wellBounds = bounds(well)
  const inputBounds = bounds(input)
  const sendBounds = bounds(send)
  check(bounds(composer).width === wellBounds.width && well.scrollWidth === well.clientWidth
    && well.scrollHeight === well.clientHeight && input instanceof HTMLInputElement && input.type === 'text'
    && send instanceof HTMLButtonElement && well.contains(send)
    && [input, phrases, send, meter].every(inViewport)
    && inputBounds.left < sendBounds.left && inputBounds.right >= sendBounds.right
    && inputBounds.bottom <= sendBounds.top && bounds(phrases).right <= sendBounds.left
    && sendBounds.right < wellBounds.right && sendBounds.bottom <= bounds(meter).top
    && sendBounds.height === 22 && bounds(meter).height === 2, '输入卡片布局验证失败')
}

export async function runSmoke({ bridge, showMenu, notice }) {
  const { rpc, state } = bridge
  const config = state.value.confirmed
  check(Array.isArray((await rpc.get_frame_log()).entries) && /^\d+\.\d+\.\d+$/.test(state.value.app.version)
    && state.value.voices.length === 8 && config.volume === 2 && config.speed === 6 && config.pitch === 9
    && config.voice_id === 56 && !await rpc.open_external_url('file:///C:/Windows'), '初始状态验证失败')
  check(!state.value.preferences.show_bluetooth_ports, '蓝牙串口默认过滤验证失败')
  await rpc.set_show_bluetooth_ports(true)
  check((await rpc.get_initial_state()).preferences.show_bluetooth_ports, '蓝牙串口 RPC 验证失败')
  await rpc.set_show_bluetooth_ports(false)
  const phrase = '引号 " / 反斜杠 ' + String.fromCharCode(92) + ' / 汉字'
  check(await rpc.add_quick_phrase(phrase) && (await rpc.get_initial_state()).preferences.quick_phrases.includes(phrase)
    && await rpc.remove_quick_phrase(phrase), '短语 RPC 验证失败')

  notice.value = { message: '返回配置失败，检查连接。'.repeat(18), tone: 'error' }
  await nextTick()
  const status = element('announce')
  const error = element('announce-error')
  check(Number(document.querySelector('.notice-count').textContent.split('/')[1]) > 5, '长提示未分页')
  check(error.getAttribute('aria-live') === 'assertive' && error.textContent && !status.textContent, '错误公告优先级错误')
  const waiting = { message: '等待确认 · 0 / 6 秒', tone: 'busy', announcement: '等待模块确认' }
  notice.value = waiting
  await nextTick()
  const label = element('notice-pages')
  let repeated = false
  const tickObserver = new MutationObserver(() => { repeated = true })
  tickObserver.observe(status, { childList: true, characterData: true, subtree: true })
  tickObserver.observe(label, { attributes: true, attributeFilter: ['aria-label'] })
  notice.value = { ...waiting, message: '等待确认 · 1 / 6 秒' }
  await nextTick()
  repeated ||= Boolean(tickObserver.takeRecords().length)
  tickObserver.disconnect()
  check(status.getAttribute('aria-live') === 'polite' && status.textContent === waiting.announcement
    && !error.textContent && label.getAttribute('aria-label') === waiting.announcement
    && !repeated, '等待公告重复更新')
  notice.value = undefined

  const composer = element('text')
  const sound = element('sound')
  const workspace = element('workspace')
  check(!key(document.body, 'l', { ctrlKey: true }) && document.activeElement === composer
    && composer.selectionStart === 0 && composer.selectionEnd === composer.value.length, 'Ctrl+L 验证失败')
  check(composer instanceof HTMLInputElement && composer.type === 'text'
    && !key(composer, 'Enter', { repeat: true }) && !key(composer, 'Enter', { ctrlKey: true, repeat: true })
    && key(composer, 'Enter', { isComposing: true }) && key(composer, 'Enter', { keyCode: 229 }), '播报快捷键验证失败')

  element('phrases').click()
  await waitFor(() => document.querySelector('.phrase-text'), '常用短语未打开')
  check(document.querySelectorAll('.phrase-text').length === 3, '默认试音短语数量错误')
  await waitFor(() => inViewport(document.querySelector('.phrase-panel')), '短语浮层越界')
  key(document.activeElement, 'Escape')
  await waitFor(() => !document.querySelector('.phrase-panel'), 'Esc 未关闭常用短语')

  showMenu(element('topbar'), innerWidth - 1, innerHeight - 1)
  await waitFor(() => inViewport(element('settings')), '右键菜单越界')
  check([...element('settings').querySelectorAll('[role="menuitemcheckbox"]')]
    .some(item => item.textContent.includes('显示蓝牙串口')), '右键菜单缺少蓝牙串口选项')
  key(document.activeElement, 'Escape')
  await waitFor(() => !element('settings'), 'Esc 未关闭右键菜单')

  sound.disabled = false
  sound.focus()
  sound.click()
  await waitFor(() => inViewport(element('sound-drawer')) && document.activeElement.matches('#voices [aria-checked="true"]'), '音色抽屉未取得焦点')
  check(workspace.inert, '抽屉打开时主界面未锁定')
  const radios = [...element('voices').querySelectorAll('[role="radio"]')]
  check(radios.length === 8 && radios.every(inViewport), '音色卡片布局验证失败')
  const selected = document.activeElement
  const nextRadio = radios[(radios.indexOf(selected) + 1) % radios.length]
  key(selected, 'ArrowRight')
  await waitFor(() => document.activeElement === nextRadio, '音色方向键导航失败')
  document.dispatchEvent(new KeyboardEvent('keyup', { key: 'ArrowRight', bubbles: true }))
  radios[3].click()
  await waitFor(() => radios[3].getAttribute('aria-checked') === 'true', '音色直选失败')
  key(document.activeElement, 'Escape')
  await waitFor(() => !workspace.inert && document.activeElement === sound, '抽屉关闭后焦点未归还')
  sound.click()
  await waitFor(() => inViewport(element('sound-drawer')), '音色抽屉未重新打开')
  sound.disabled = true
  key(document.activeElement, 'Escape')
  await waitFor(() => !workspace.inert && document.activeElement === composer, '禁用触发按钮后焦点未回到文本框')

  showMenu(element('topbar'), 350, 32)
  await waitFor(() => inViewport(element('settings')), '右键菜单未重新打开')
  const previewItem = [...element('settings').querySelectorAll('[role="menuitem"]')]
    .find(item => item.textContent.includes('硬件联调帧预览'))
  previewItem.click()
  await waitFor(() => inViewport(element('frame-drawer')) && workspace.inert, '帧预览抽屉未打开')
  document.querySelector('.drawer-shade').dispatchEvent(new PointerEvent('pointerdown', {
    button: 0, pointerType: 'mouse', bubbles: true, cancelable: true,
  }))
  await waitFor(() => !workspace.inert && document.activeElement === composer, '点击遮罩关闭帧预览失败')
  verifyLayout()
}
