// POSIX hosts expose one WebKit message channel. Windows injects Saucer directly.
const channel = window.webkit?.messageHandlers?.ydi
if (channel && !window.saucer) {
  let serial = 0
  const pending = new Map()
  window.ydiReply = (id, value) => {
    pending.get(id)?.(value)
    pending.delete(id)
  }
  window.saucer = {
    exposed: new Proxy({}, {
      get: (_, method) => (first, second) => new Promise(resolve => {
        const id = ++serial
        pending.set(id, resolve)
        channel.postMessage(JSON.stringify({
          id, method, text: typeof first === 'string' ? first : '',
          value: typeof first === 'string' ? 0 : Number(first) || 0, second: second || 0,
          dark: matchMedia('(prefers-color-scheme: dark)').matches,
        }))
      }),
    }),
  }
  matchMedia('(prefers-color-scheme: dark)').onchange = () => window.saucer.exposed.system_theme()
}
