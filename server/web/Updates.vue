<script setup lang="ts">
import { computed, onMounted, onUnmounted, ref } from 'vue'
import { ElButton, ElDialog, ElIcon } from 'element-plus'
import { UploadFilled } from '@element-plus/icons-vue'
import { ApiError, request } from './api'

interface Check { supported: boolean; current: string; arch: string; target: { version: string; notes: string } }
interface Result { state: string; current: string; target: string }
const locationHost = window.location.host
const props = defineProps<{ version: string }>()
const info = ref<Check>(), open = ref(false), busy = ref(false), message = ref(''), state = ref('')
const key = 'radar-update-task'
const id = ref(sessionStorage.getItem(key) || '')
const target = ref(''), actual = ref(props.version)
const waiting = computed(() => ['applying','preparing'].includes(state.value))
const finished = computed(() => ['completed','restored'].includes(state.value))
let timer: number | undefined
let stopped = false

async function check(force: boolean) {
  busy.value = true
  message.value = state.value = ''
  try {
    info.value = await request<Check>('update' + (force ? '?force=1' : ''))
    target.value = info.value.target.version
  } catch (e) { message.value = e instanceof ApiError ? e.message : '版本检查失败，请稍后再试' }
  finally { busy.value = false }
}
function forget() {
  sessionStorage.removeItem(key)
  id.value = ''
}
async function poll(start = Date.now()) {
  if (stopped) return
  try {
    const result = await request<Result>('update/result',{id:id.value})
    if (stopped) return
    actual.value = result.current
    target.value = result.target
    state.value = result.state
    if (state.value === 'completed' && actual.value !== target.value) state.value = 'applying'
    if (!waiting.value) {
      if (state.value !== 'ready') forget()
      return
    }
  } catch (e) {
    if (e instanceof ApiError && e.status === 404) {
      message.value = e.message
      state.value = ''
      forget()
      return
    }
  }
  if (Date.now()-start > 180000) {
    state.value = 'unknown'
    message.value = '暂时无法确认结果，请稍后查询或通过 SSH 查看服务状态。'
    return
  }
  timer = window.setTimeout(() => poll(start),1500)
}
async function submit(action: 'prepare'|'apply') {
  busy.value = true
  message.value = ''
  try {
    const reply = await request<{id:string}>('update',{action,version:target.value,id:id.value})
    id.value = reply.id
    sessionStorage.setItem(key,id.value)
    state.value = action==='prepare' ? 'preparing' : 'applying'
    await poll()
  } catch (e) {
    if (action==='apply' && !(e instanceof ApiError)) {
      state.value = 'applying'
      await poll()
    } else message.value = e instanceof ApiError ? e.message : '无法提交任务，请稍后重试'
  } finally { busy.value = false }
}
onMounted(async ()=>{
  if (!id.value) return check(false)
  open.value = true
  state.value = 'applying'
  await poll()
})
onUnmounted(()=>{ stopped=true; window.clearTimeout(timer) })
function reload() { window.location.reload() }
</script>

<template>
  <button class="update-entry" aria-label="服务端更新" title="服务端更新" @click="open=true">
    <ElIcon :size="17"><UploadFilled /></ElIcon><span>v{{ actual }}</span>
    <i v-if="target && !finished"></i>
  </button>
  <ElDialog v-model="open" title="服务端更新" width="468px" align-center :close-on-click-modal="false">
    <p>{{ locationHost }} · 当前版本 v{{ actual }}</p>
    <p v-if="message" role="alert">{{ message }}</p>
    <p v-else-if="waiting" role="status">{{ state==='preparing' ? '正在下载并校验' : '正在等待服务恢复' }} · v{{ target }}</p>
    <p v-else-if="state==='completed'" class="notice">更新成功，已验证运行版本 v{{ actual }}。请重新登录。</p>
    <p v-else-if="state==='restored'">更新未生效，当前仍在运行 v{{ actual }}。</p>
    <p v-else-if="state==='failed'" role="alert">更新失败，请检查服务日志和当前运行状态。</p>
    <p v-else-if="busy" role="status">正在检查版本…</p>
    <template v-else-if="target">
      <b>目标版本 v{{ target }}</b>
      <p class="notes">{{ info?.target.notes || '暂无发布说明' }}</p>
      <p v-if="state==='ready'" class="notice">校验通过。重启预计中断 5 至 30 秒，保留配置和账号目录。请确认版本兼容性并提前备份。</p>
    </template>
    <p v-else-if="!info?.supported">在线更新需要通过 Linux 安装脚本启用 systemd 更新服务。</p>
    <p v-else>当前已是最新版本。</p>
    <template #footer>
      <ElButton v-if="finished" type="primary" @click="reload">重新加载</ElButton>
      <ElButton v-else-if="state==='unknown'" @click="message='';state='applying';poll()">查询结果</ElButton>
      <template v-else-if="!waiting">
        <ElButton :loading="busy" @click="forget();check(true)">手动检查</ElButton>
        <ElButton v-if="state==='ready'" type="primary" :disabled="busy" @click="submit('apply')">应用并重启</ElButton>
        <ElButton v-else-if="target && !message" type="primary" :disabled="busy" @click="submit('prepare')">下载并校验</ElButton>
      </template>
    </template>
  </ElDialog>
</template>

<style scoped>
.update-entry { display:flex;align-items:center;gap:6px;position:relative;background:none;color:var(--mute);padding:7px;border-radius:6px;font-size:13px }
.update-entry:hover { background:var(--soft);color:var(--focus) }
.update-entry i:not(.el-icon) { position:absolute;top:2px;right:1px;width:7px;height:7px;border-radius:50%;background:#e44d43 }
.notes { white-space:pre-wrap;max-height:230px;overflow:auto;overflow-wrap:anywhere }
@media(max-width:740px) { .update-entry span { display:none } }
</style>
