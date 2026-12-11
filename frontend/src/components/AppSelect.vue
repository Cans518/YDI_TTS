<script setup>
import { Check, ChevronDown } from 'lucide-vue-next'
import {
  SelectContent, SelectIcon, SelectItem, SelectItemIndicator, SelectItemText, SelectPortal,
  SelectRoot, SelectTrigger, SelectValue, SelectViewport,
} from 'reka-ui'

defineProps({ label: String, id: String, options: Array, placeholder: String, disabled: Boolean })
const value = defineModel()
const open = defineModel('open', { default: false })
</script>

<template>
  <SelectRoot v-model="value" v-model:open="open" :disabled="disabled">
    <SelectTrigger :id="id" class="select-trigger flex items-center justify-between gap-2" :aria-label="label">
      <SelectValue class="truncate" :placeholder="placeholder" />
      <SelectIcon as-child><ChevronDown :size="14" class="select-chevron shrink-0" /></SelectIcon>
    </SelectTrigger>
    <SelectPortal>
      <SelectContent class="overlay-surface select-content" position="popper" :side-offset="5" :collision-padding="8">
        <SelectViewport class="select-viewport fine-scroll">
          <SelectItem v-for="option in options" :key="option.id" :value="option.id" class="overlay-item">
            <SelectItemText>{{ option.label }}</SelectItemText>
            <SelectItemIndicator as-child><Check :size="13" class="select-check ml-auto shrink-0" /></SelectItemIndicator>
          </SelectItem>
        </SelectViewport>
      </SelectContent>
    </SelectPortal>
  </SelectRoot>
</template>
