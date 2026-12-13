// POSIX hosts expose one WebKit message channel. Windows injects Saucer directly.
const channel = window.webkit?.messageHandlers?.ydi
if (channel && !window.saucer) {
  let serial = 0
  const pending = new Map()
  function finish(id) {
    const request = pending.get(id)
    if (!request) return
    pending.delete(id)
    clearTimeout(request.timer)
    return request
  }
  window.ydiReply = (id, value) => finish(id)?.resolve(value)
  window.ydiReject = (id, message) => finish(id)?.reject(new Error(message))
  window.saucer = {
    exposed: new Proxy({}, {
      get: (_, method) => (first, second) => new Promise((resolve, reject) => {
        const id = ++serial
        const timer = setTimeout(() => window.ydiReject(id, 'RPC timed out: ' + method), 15_000)
        pending.set(id, { resolve, reject, timer })
        try {
          channel.postMessage(JSON.stringify({
            id, method, text: typeof first === 'string' ? first : '',
            value: typeof first === 'string' ? 0 : Number(first) || 0, second: second || 0,
            dark: matchMedia('(prefers-color-scheme: dark)').matches,
          }))
        } catch (error) {
          finish(id)?.reject(error)
        }
      }),
    }),
  }
  matchMedia('(prefers-color-scheme: dark)').onchange = () => window.saucer.exposed.system_theme().catch(console.error)
}
