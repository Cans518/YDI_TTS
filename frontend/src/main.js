import './native.js'
import { createApp, shallowRef } from 'vue'
import App from './App.vue'
import './styles/theme.css'

const rpc = window.saucer?.exposed
const startupError = shallowRef('')
const app = createApp(App, { startupError })
app.config.errorHandler = async (error) => {
  console.error(error)
  if (startupError.value) return
  startupError.value = '界面初始化失败，请重新启动程序。'
  try {
    await rpc?.ui_failed(String(error))
  } catch (reportingError) {
    console.error(reportingError)
  }
}
app.mount('#app')
