<script setup>
import { computed, ref } from 'vue'
import { Bookmark, BookmarkPlus, History, ListChecks, Sparkles, Trash2, X } from 'lucide-vue-next'
import { PopoverContent, PopoverPortal, PopoverRoot, PopoverTrigger } from 'reka-ui'
import Hint from './Hint.vue'

const props = defineProps({ preferences: Object, text: String, valid: Boolean })
const emit = defineEmits(['fill', 'command', 'favorite'])
const open = defineModel('open')
const focusText = ref(false)
const defaults = [
  '这是一段测试文本，用于测试语音合成效果。',
  '您好，长风语音模块已连接，当前播报清晰正常。',
  '一二三四五六七八九十，今天天气晴朗，微风和煦。',
]
const groups = computed(() => [
  { name: '默认试音', icon: Sparkles, texts: defaults },
  { name: '我的收藏', icon: Bookmark, texts: props.preferences.quick_phrases, empty: '暂无收藏短语', favorites: true },
  { name: '最近历史', icon: History, texts: props.preferences.recent_history, empty: '暂无播报历史' },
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
    <Hint text="常用短语与历史">
      <PopoverTrigger id="phrases" class="icon-button composer-button ml-auto" aria-label="常用短语与历史">
        <ListChecks :size="15" />
      </PopoverTrigger>
    </Hint>
    <PopoverPortal>
      <PopoverContent class="overlay-surface phrase-panel" aria-label="常用短语与历史" align="end" side="top"
        :side-offset="6" :collision-padding="8" prioritize-position @close-auto-focus="restore">
        <div class="phrase-tools flex items-center justify-between gap-2">
          <button class="glass" :disabled="!canFavorite" @click="favorite">
            <BookmarkPlus :size="14" />收藏当前文本
          </button>
          <button class="glass" :disabled="!preferences.recent_history.length"
            @click="emit('command', 'clear_recent_history')"><Trash2 :size="14" />清空历史</button>
        </div>
        <div class="phrase-groups fine-scroll">
          <section v-for="group in groups" :key="group.name" class="phrase-group">
            <h2><component :is="group.icon" :size="13" />{{ group.name }}
              <span v-if="group.empty" class="phrase-count">{{ group.texts.length }}</span></h2>
            <ul>
              <li v-for="phrase in group.texts" :key="phrase" class="flex items-center gap-1">
                <button class="phrase-text truncate" :title="phrase" @click="choose(phrase)">{{ phrase }}</button>
                <button v-if="group.favorites" class="icon-button composer-button close-button shrink-0"
                  :aria-label="'删除短语 ' + phrase" @click="emit('command', 'remove_quick_phrase', phrase)"><X :size="13" /></button>
              </li>
              <li v-if="!group.texts.length" class="phrase-empty">{{ group.empty }}</li>
            </ul>
          </section>
        </div>
      </PopoverContent>
    </PopoverPortal>
  </PopoverRoot>
</template>
