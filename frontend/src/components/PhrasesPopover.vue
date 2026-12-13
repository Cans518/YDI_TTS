<script setup>
import { computed, ref } from 'vue'
import { BookmarkPlus, ListChecks, Trash2, X } from 'lucide-vue-next'
import { PopoverContent, PopoverPortal, PopoverRoot, PopoverTrigger, TabsContent, TabsList, TabsRoot, TabsTrigger } from 'reka-ui'
import Hint from './Hint.vue'

const props = defineProps({ preferences: Object, text: String, valid: Boolean })
const emit = defineEmits(['fill', 'command', 'favorite'])
const open = defineModel('open')
const focusText = ref(false)
const tab = ref('defaults')
const defaults = [
  '你好，欢迎使用长风 TTS，当前语音播报清晰流畅。',
  '长风串口语音模块已就绪，可调节音量、语速与音色。',
  '一二三四五六七八九十，今天天气晴朗，微风和煦。',
]
const groups = computed(() => [
  { id: 'defaults', name: '默认试音', texts: defaults },
  { id: 'favorites', name: '我的收藏', texts: props.preferences.quick_phrases, empty: '暂无收藏，点击上方「收藏当前」即可保存' },
  { id: 'history', name: '最近历史', texts: props.preferences.recent_history, empty: '暂无播报历史' },
])
const canFavorite = computed(() => props.valid && !props.preferences.quick_phrases.includes(props.text)
  && props.preferences.quick_phrases.length < props.preferences.quick_phrase_limit)

function choose(text) {
  focusText.value = true
  open.value = false
  emit('fill', text)
}

function favorite() {
  focusText.value = true
  open.value = false
  emit('favorite')
}

function restore(event) {
  if (!focusText.value) return
  event.preventDefault()
  focusText.value = false
}
</script>

<template>
  <PopoverRoot v-model:open="open">
    <Hint text="试音短语与播报历史">
      <PopoverTrigger id="phrases" class="icon-button composer-button ml-auto" aria-label="试音短语与播报历史">
        <ListChecks :size="15" />
      </PopoverTrigger>
    </Hint>
    <PopoverPortal>
      <PopoverContent class="overlay-surface phrase-panel" aria-label="试音短语与播报历史" align="end" side="top"
        :side-offset="6" :collision-padding="8" prioritize-position @close-auto-focus="restore">
        <TabsRoot v-model="tab" class="phrase-tabs">
          <TabsList class="phrase-segments" aria-label="短语分类" loop>
            <TabsTrigger v-for="group in groups" :key="group.id" :value="group.id" class="phrase-tab">
              {{ group.name }}<span v-if="group.empty" class="phrase-count">{{ group.texts.length }}</span>
            </TabsTrigger>
          </TabsList>
          <div class="phrase-tools">
            <button v-if="tab === 'history'" class="glass" :disabled="!preferences.recent_history.length"
              @click="emit('command', 'clear_recent_history')"><Trash2 :size="13" />清空历史</button>
            <button class="glass" :disabled="!canFavorite" @click="favorite">
              <BookmarkPlus :size="13" />收藏当前
            </button>
          </div>
          <TabsContent v-for="group in groups" :key="group.id" :value="group.id" class="phrase-page fine-scroll">
            <ul>
              <li v-for="phrase in group.texts" :key="phrase" class="flex items-center gap-1">
                <button class="phrase-text truncate" :title="phrase" @click="choose(phrase)">{{ phrase }}</button>
                <button v-if="group.id === 'favorites'" class="icon-button composer-button close-button shrink-0"
                  :aria-label="'删除短语 ' + phrase" @click="emit('command', 'remove_quick_phrase', phrase)"><X :size="13" /></button>
              </li>
              <li v-if="!group.texts.length" class="phrase-empty">{{ group.empty }}</li>
            </ul>
          </TabsContent>
        </TabsRoot>
      </PopoverContent>
    </PopoverPortal>
  </PopoverRoot>
</template>
