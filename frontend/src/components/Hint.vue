<script setup>
import { TooltipContent, TooltipPortal, TooltipRoot, TooltipTrigger } from 'reka-ui'

defineProps({ text: String })
</script>

<template>
  <TooltipRoot>
    <TooltipTrigger as-child><slot /></TooltipTrigger>
    <TooltipPortal>
      <TooltipContent class="hint" :side-offset="6" :collision-padding="8">{{ text }}</TooltipContent>
    </TooltipPortal>
  </TooltipRoot>
</template>
