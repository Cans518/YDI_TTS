<script setup>
import { Check } from 'lucide-vue-next'
import { SliderRange, SliderRoot, SliderThumb, SliderTrack } from 'reka-ui'
import Hint from './Hint.vue'

defineProps({ label: String, value: Number, badge: String, tone: String, disabled: Boolean, showEndpoints: Boolean })
const emit = defineEmits(['change', 'apply'])
const badges = { applied: '已设置', read: '已读取', none: '设置' }
</script>

<template>
  <div class="level-row grid items-center gap-2.5" :class="{ 'with-apply': badge, 'with-endpoints': showEndpoints }">
    <span>{{ label }}</span>
    <SliderRoot class="level-slider" :model-value="[value + 1]" :min="1" :max="5" :step="1"
      :disabled="disabled" thumb-alignment="overflow" @update:model-value="emit('change', $event[0] - 1)">
      <SliderTrack class="level-track">
        <SliderRange class="level-fill" />
        <span class="level-ticks" aria-hidden="true">
          <i v-for="step in 5" :key="step" :class="{ reached: step <= value + 1 }"></i>
        </span>
      </SliderTrack>
      <Hint :text="label + ' · 第 ' + (value + 1) + ' 档'">
        <SliderThumb class="level-thumb" :aria-label="label" :aria-valuetext="'第 ' + (value + 1) + ' 档'">
          {{ value + 1 }}
        </SliderThumb>
      </Hint>
    </SliderRoot>
    <div v-if="showEndpoints" class="level-endpoints flex justify-between" aria-hidden="true">
      <span>低</span><span>高</span>
    </div>
    <output v-else>{{ value + 1 }} / 5</output>
    <button v-if="badge" class="tone" :class="tone" :disabled="disabled" @click="emit('apply')">
      <Check v-if="badge !== 'none'" :size="12" />{{ badges[badge] }}
    </button>
  </div>
</template>
