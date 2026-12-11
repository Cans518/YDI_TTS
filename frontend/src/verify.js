import { nextTick } from 'vue'

const element = id => document.getElementById(id)
const check = (condition, message) => { if (!condition) throw new Error(message) }
const bounds = node => node.getBoundingClientRect()
const noOverflow = node => node.scrollWidth <= node.clientWidth && node.scrollHeight <= node.clientHeight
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

async function verifySliderThumb(thumb) {
  const hint = thumb.closest('[title], [aria-describedby], [data-state="delayed-open"], [data-state="instant-open"], [data-state="closed"]')
  check(thumb.matches('[role="slider"][aria-label][aria-valuetext]') && /^[1-5]$/.test(thumb.textContent.trim())
    && !thumb.closest('.level-slider').contains(hint), '滑块数字、无障碍名称或气泡验证失败')
  thumb.focus({ preventScroll: true })
  thumb.dispatchEvent(new PointerEvent('pointermove', { bubbles: true, pointerType: 'mouse' }))
  await new Promise(resolve => setTimeout(resolve, 400))
  check(!document.querySelector('[role="tooltip"], .hint'), '滑块聚焦或悬停时出现气泡')
}

export function verifyLayout() {
  const root = document.documentElement
  const top = element('topbar')
  const items = [...top.querySelectorAll('h1, .brand-links, .connection, .micro')]
  check(innerWidth === 560 && innerHeight === 274 && [root, document.body, element('app')].every(noOverflow),
    '固定窗口布局验证失败')
  const controls = [...top.querySelectorAll('.micro')]
  check(bounds(top).height === 30 && controls.length === 3 && controls[2] === element('close-app')
    && controls.every(control => bounds(control).width === 24 && bounds(control).height === 24)
    && items.every((item, i) => inViewport(item)
    && (!i || bounds(item).left >= bounds(items[i - 1]).right)), '顶栏布局验证失败')
  const actions = [...root.querySelectorAll('.action-bar > button')]
  check(actions.length === 3 && /^测试连接\/音色音调\/(读取配置|读取中)$/.test(actions.map(button => button.textContent.trim()).join('/'))
    && actions.every(button => bounds(button).height === 27 && Math.abs(bounds(button).width - bounds(actions[0]).width) < 1),
  '底部操作栏布局验证失败')
  const rows = [...document.querySelectorAll('#panel > *, .action-bar, #notice')]
  check(rows.every((row, i) => inViewport(row) && row.scrollWidth <= row.clientWidth
    && (!i || bounds(row).top >= bounds(rows[i - 1]).bottom)), '主界面行布局验证失败')
  const portToggle = rows[0].querySelector('.tone')
  check(bounds(portToggle).width === 84 && bounds(portToggle).height === 26
    && rows.slice(2, 4).every(row => {
      const button = bounds(row.querySelector('.tone'))
      return bounds(row).height === 25 && button.height === 24 && button.left === bounds(portToggle).left
    }), '右侧命令列布局验证失败')

  const composer = root.querySelector('.composer')
  const well = composer.querySelector('.text-well')
  const input = element('text')
  const send = element('send')
  const phrases = element('phrases')
  const meter = well.querySelector('.byte-meter')
  const wellBounds = bounds(well)
  const inputBounds = bounds(input)
  const sendBounds = bounds(send)
  check(bounds(composer).width === wellBounds.width && wellBounds.height === 54 && noOverflow(well)
    && input instanceof HTMLInputElement && input.type === 'text'
    && send instanceof HTMLButtonElement && well.contains(send)
    && [input, phrases, send, meter].every(inViewport)
    && inputBounds.left < sendBounds.left && inputBounds.right >= sendBounds.right
    && inputBounds.bottom <= sendBounds.top + 0.01 && bounds(phrases).right <= sendBounds.left
    && sendBounds.right < wellBounds.right && sendBounds.bottom <= bounds(meter).top
    && sendBounds.height === 22 && bounds(meter).height === 2, '输入卡片布局验证失败')
}

export async function runSmoke({ bridge, showMenu, notice }) {
  const { rpc, state } = bridge
  const config = state.value.confirmed
  check(Array.isArray((await rpc.get_frame_log()).entries) && /^\d+\.\d+\.\d+(?:-[0-9A-Za-z.-]+)?$/.test(state.value.app.version)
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

  const initial = state.value
  const sliders = [...element('panel').querySelectorAll('.level-thumb')]
  check(sliders.length === 2, '主界面滑块数量错误')
  state.value = { ...initial, can_operate: true }
  await nextTick()
  for (const thumb of sliders) await verifySliderThumb(thumb)
  state.value = initial
  await nextTick()

  element('phrases').click()
  await waitFor(() => document.querySelector('.phrase-text'), '常用短语未打开')
  const phrasePanel = document.querySelector('.phrase-panel')
  await waitFor(() => inViewport(phrasePanel), '短语浮层越界')
  const tabs = [...phrasePanel.querySelectorAll('[role="tab"]')]
  const activePage = () => phrasePanel.querySelector('[role="tabpanel"][data-state="active"]')
  const clearHistory = () => [...phrasePanel.querySelectorAll('button')].some(button => button.textContent.includes('清空历史'))
  check(bounds(phrasePanel).width === 348 && noOverflow(phrasePanel) && tabs.length === 3
    && activePage()?.querySelectorAll('.phrase-text').length === 3 && !clearHistory(), '默认试音标签布局验证失败')
  const selectTab = tab => tab.dispatchEvent(new MouseEvent('mousedown', { bubbles: true, button: 0 }))
  selectTab(tabs[1])
  await waitFor(() => tabs[1].getAttribute('aria-selected') === 'true' && activePage()?.id === tabs[1].getAttribute('aria-controls')
    && activePage().querySelectorAll('.phrase-text').length === state.value.preferences.quick_phrases.length, '我的收藏标签切换失败')
  selectTab(tabs[2])
  await waitFor(() => tabs[2].getAttribute('aria-selected') === 'true' && clearHistory()
    && activePage()?.textContent.includes('暂无播报历史') && inViewport(phrasePanel) && noOverflow(phrasePanel), '最近历史标签切换失败')
  key(document.activeElement, 'Escape')
  await waitFor(() => !document.querySelector('.phrase-panel'), 'Esc 未关闭常用短语')

  for (const [x, y] of [[1, 1], [innerWidth - 1, 1], [1, innerHeight - 1], [innerWidth - 1, innerHeight - 1]]) {
    showMenu(workspace, x, y)
    await waitFor(() => inViewport(element('settings')), '右键菜单越界')
    const menu = element('settings')
    const themes = [...menu.querySelectorAll('[role="menuitemradio"]')]
    const toggles = [...menu.querySelectorAll('[role="menuitemcheckbox"]')]
    check(bounds(menu).height <= 175 && noOverflow(menu) && themes.length === 3
      && themes.every(theme => bounds(theme).top === bounds(themes[0]).top)
      && themes.filter(theme => theme.getAttribute('aria-checked') === 'true').length === 1
      && toggles.length === 3 && toggles.some(item => item.textContent.includes('显示蓝牙串口')), '右键菜单紧凑布局验证失败')
    key(document.activeElement, 'Escape')
    await waitFor(() => !element('settings'), 'Esc 未关闭右键菜单')
  }

  state.value = { ...initial, can_operate: true }
  await nextTick()
  sound.focus()
  sound.click()
  await waitFor(() => inViewport(element('sound-drawer')) && document.activeElement.matches('#voices [aria-checked="true"]'), '音色抽屉未取得焦点')
  check(workspace.inert, '抽屉打开时主界面未锁定')
  const radios = [...element('voices').querySelectorAll('[role="radio"]')]
  check(bounds(element('sound-drawer')).width === 404 && noOverflow(element('sound-drawer'))
    && radios.length === 8 && radios.every((radio, index) => inViewport(radio)
      && bounds(radio).left === bounds(radios[index % 4]).left
      && bounds(radio).top === bounds(radios[index - index % 4]).top
      && radio.querySelector('.voice-number').textContent === '0' + (index + 1))
    && bounds(radios[4]).top >= bounds(radios[0]).bottom
    && bounds(radios[1]).left > bounds(radios[0]).left, '音色卡片布局验证失败')
  const selected = document.activeElement
  const nextRadio = radios[(radios.indexOf(selected) + 1) % radios.length]
  key(selected, 'ArrowRight')
  await waitFor(() => document.activeElement === nextRadio && nextRadio.getAttribute('aria-checked') === 'true', '音色横向键导航失败')
  document.dispatchEvent(new KeyboardEvent('keyup', { key: 'ArrowRight', bubbles: true }))
  radios[3].click()
  await waitFor(() => radios[3].getAttribute('aria-checked') === 'true', '音色直选失败')
  radios[3].focus()
  key(radios[3], 'ArrowDown')
  await waitFor(() => document.activeElement === radios[7] && radios[7].getAttribute('aria-checked') === 'true', '音色向下导航失败')
  key(radios[7], 'ArrowUp')
  await waitFor(() => document.activeElement === radios[3] && radios[3].getAttribute('aria-checked') === 'true', '音色向上导航失败')
  document.dispatchEvent(new KeyboardEvent('keyup', { key: 'ArrowUp', bubbles: true }))
  await verifySliderThumb(element('sound-drawer').querySelector('.level-thumb'))
  key(document.activeElement, 'Escape')
  await waitFor(() => !workspace.inert && document.activeElement === sound, '抽屉关闭后焦点未归还')

  const moduleVoice = { id: 255, label: '模块音色 · ID 255', built_in: false }
  state.value = { ...state.value, voices: [...initial.voices, moduleVoice],
    confirmed_sound: { ...initial.confirmed_sound, voice_id: moduleVoice.id } }
  await nextTick()
  sound.click()
  await waitFor(() => inViewport(element('sound-drawer')) && inViewport(document.querySelector('.module-voice')), '模块音色卡片越界')
  const moduleCard = document.querySelector('.module-voice')
  check(element('voices').querySelectorAll('[role="radio"]').length === 9 && noOverflow(element('sound-drawer'))
    && moduleCard.textContent.trim() === moduleVoice.label && moduleCard.getAttribute('aria-checked') === 'true'
    && document.activeElement === moduleCard && bounds(moduleCard).width === bounds(element('voices')).width
    && bounds(moduleCard).bottom < bounds(element('sound-drawer').querySelector('.level-row')).top, '模块音色布局验证失败')
  state.value = initial
  await nextTick()
  key(document.activeElement, 'Escape')
  await waitFor(() => !workspace.inert && document.activeElement === composer, '禁用触发按钮后焦点未回到文本框')

  showMenu(element('topbar'), 350, 32)
  await waitFor(() => inViewport(element('settings')), '右键菜单未重新打开')
  const previewItem = [...element('settings').querySelectorAll('[role="menuitem"]')]
    .find(item => item.textContent.includes('硬件联调帧预览'))
  previewItem.click()
  await waitFor(() => inViewport(element('frame-drawer')) && workspace.inert, '帧预览抽屉未打开')
  const commandFrame = 'FD 00 07 01 01 5B 6D 35 36 5D'
  window.__YDI_ON_FRAMES__({ entries: [commandFrame, commandFrame.repeat(15)].map(hex => ({ hex, direction: 'tx', timestamp_ms: 0 })) })
  await nextTick()
  const frameDrawer = element('frame-drawer')
  const [standard, long] = frameDrawer.querySelectorAll('.frame-row code')
  check(bounds(frameDrawer).width === 424 && noOverflow(frameDrawer) && noOverflow(standard)
    && standard.textContent === commandFrame && bounds(standard).height === bounds(long).height
    && getComputedStyle(standard).whiteSpace === 'nowrap' && !frameDrawer.querySelector('.frame-status').textContent,
  '帧预览单行布局验证失败')
  document.querySelector('.drawer-shade').dispatchEvent(new PointerEvent('pointerdown', {
    button: 0, pointerType: 'mouse', bubbles: true, cancelable: true,
  }))
  await waitFor(() => !workspace.inert && document.activeElement === composer, '点击遮罩关闭帧预览失败')
  verifyLayout()
}
