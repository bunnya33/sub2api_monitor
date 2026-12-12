<script setup lang="ts">
import type { Component } from 'vue'
import { ElIcon, ElTooltip } from 'element-plus'
defineProps<{ icon: Component; label: string }>()
defineOptions({ inheritAttrs: false })
</script>

<template>
  <ElTooltip :content="label" :show-after="350" :hide-after="0" placement="top">
    <button type="button" class="tool" :aria-label="label" v-bind="$attrs">
      <ElIcon :size="17"><component :is="icon" /></ElIcon>
    </button>
  </ElTooltip>
</template>
