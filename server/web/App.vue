<script setup lang="ts">
import { computed, onMounted, ref, watch } from 'vue'
import { ElButton, ElCheckbox, ElCheckboxGroup, ElDialog, ElIcon, ElInput, ElMessage, ElPagination, ElSegmented, ElSwitch } from 'element-plus'
import { CircleCheckFilled, CopyDocument, Delete, EditPen, Key, Lock, Moon, Plus, Refresh, Search, Sunny, SwitchButton, User, Monitor, WarningFilled } from '@element-plus/icons-vue'
import logo from '../../assets/app.png'
import { ApiError, request, type Directory, type Viewer } from './api'
import Tool from './Tool.vue'
import Updates from './Updates.vue'

const directory = ref<Directory>()
const ready = ref(false), busy = ref(false), error = ref('')
const username = ref(''), password = ref('')
const dark = ref(document.documentElement.classList.contains('dark'))
function theme() {
  dark.value = !dark.value
  document.documentElement.classList.toggle('dark', dark.value)
  localStorage.setItem('theme', dark.value ? 'dark' : 'light')
}
const query = ref(''), status = ref('all'), page = ref(1)
const viewers = computed(() => directory.value?.viewers || [])
const sources = computed(() => directory.value?.sources || [])
const sourceNames = computed(() => new Map(sources.value.map(s => [s.id, s.name])))
function sourceLabel(id: number) { return sourceNames.value.get(id) || ('#' + id + ' 暂不可用') }
const filters = computed(() => {
  const n = viewers.value.length, off = viewers.value.filter(v => v.disabled).length
  return [{ label:'全部 ' + n, value:'all' }, { label:'启用 ' + (n-off), value:'active' }, { label:'停用 ' + off, value:'off' }]
})
const filtered = computed(() => {
  const q = query.value.trim().toLowerCase()
  return viewers.value.filter(v => (status.value === 'all' || v.disabled === (status.value === 'off')) &&
    (v.name.toLowerCase().includes(q) || (v.all ? sources.value.map(s => s.id) : v.ids).some(id => sourceLabel(id).toLowerCase().includes(q))))
})
watch([query,status], () => page.value = 1)
const size = 12
const rows = computed(() => filtered.value.slice((page.value-1)*size, page.value*size))
const time = (stamp: number) => stamp ? new Date(stamp).toLocaleString('sv-SE').slice(0,16) : '未记录'

const actions = { create:'新建查看账号', scope:'编辑授权', disable:'停用账号', enable:'启用账号', rotate:'重置密码', revoke:'强制下线', delete:'删除账号' }
type Action = keyof typeof actions
const action = ref<Action>('create'), open = ref(false), secret = ref('')
const editor = computed(() => ['create','scope'].includes(action.value))
const name = ref(''), revision = ref(''), all = ref(false), ids = ref<number[]>([]), sourceQuery = ref('')
const missing = ref<number[]>([])
const choices = computed(() => [...sources.value, ...missing.value.map(id => ({id,name:'暂不可用',platform:''}))]
  .filter(s => [s.name, s.platform, '#'+s.id].join(' ').toLowerCase().includes(sourceQuery.value.trim().toLowerCase())))
const warning = computed(() => ({
  create:'', scope:'', disable:'所有已登录的设备将立即下线，停用期间无法登录。',
  enable:'该查看账号将恢复原有权限，需要重新登录。',
  rotate:'旧密码将立即失效，所有设备需要使用新密码登录。',
  revoke:'所有设备需要重新登录，当前密码和授权范围保持不变。',
  delete:'所有设备将立即下线。此操作不可撤销，不影响上游账号。'
})[action.value])
function edit(kind: Action, v?: Viewer) {
  action.value = kind
  name.value = v?.name || ''
  revision.value = v?.revision || ''
  all.value = v?.all || false
  ids.value = [...(v?.ids || [])]
  missing.value = ids.value.filter(id => !sourceNames.value.has(id))
  sourceQuery.value = error.value = secret.value = ''
  open.value = true
}
function clear() {
  directory.value = undefined
  open.value = false
  query.value = password.value = secret.value = name.value = sourceQuery.value = ''
  status.value = 'all'
  ids.value = []
}
async function run(fn: () => Promise<void>, initial = false) {
  if (busy.value) return
  busy.value = true
  error.value = ''
  try { await fn() }
  catch (e) {
    if (e instanceof ApiError && e.status === 401) {
      clear()
      if (initial) return
    }
    error.value = e instanceof ApiError ? e.message : '与管理服务连接失败，请稍后重试'
  } finally { busy.value = false; ready.value = true }
}
async function load() {
  directory.value = await request<Directory>('viewers')
  page.value = Math.max(1,Math.min(page.value,Math.ceil(filtered.value.length/size)))
}
onMounted(() => run(load,true))
function login() {
  run(async () => {
    await request('login',{username:username.value.trim(),password:password.value})
    password.value = ''
    await load()
  })
}
function logout() {
  run(async () => { await request('logout',{}); clear() })
}
function submit() {
  run(async () => {
    name.value = name.value.trim()
    if (editor.value && !all.value && !ids.value.length) { error.value='请至少选择一个上游账号';return }
    const result = await request<{password?:string}>('viewers',{
      action:action.value,name:name.value,revision:revision.value,
      ...(editor.value ? {all:all.value,ids:all.value?[]:ids.value} : {})
    })
    if (result.password) secret.value = result.password
    else { open.value = false; ElMessage.success(actions[action.value] + '成功') }
    if (action.value === 'create') { status.value = 'all';query.value = '';page.value = 1 }
    await load()
  })
}
async function copy() {
  try { await navigator.clipboard.writeText(secret.value);ElMessage.success('密码已复制') }
  catch { ElMessage.error('复制失败，请手动选中密码复制') }
}
</script>

<template>
  <header class="site-header">
    <div class="wrap bar">
      <img :src="logo" width="32" height="32" alt="">
      <strong>Sub2API Radar</strong><span class="divider"></span><span class="subtitle">管理后台</span>
      <div class="spacer"></div>
      <Updates v-if="directory" :version="directory.version" />
      <Tool :icon="dark ? Sunny : Moon" :label="dark ? '浅色模式' : '深色模式'" @click="theme" />
      <template v-if="directory">
        <span class="divider"></span>
        <span class="admin"><ElIcon><User /></ElIcon>{{ directory.admin }}</span>
        <Tool :icon="SwitchButton" label="退出登录" :disabled="busy" @click="logout" />
      </template>
    </div>
  </header>

  <main v-if="!ready" class="center" role="status">正在载入账号…</main>
  <main v-else-if="!directory" class="center">
    <form class="login" @submit.prevent="login">
      <img :src="logo" width="48" height="48" alt="">
      <h1>管理员登录</h1>
      <label for="username">管理员账号</label>
      <ElInput id="username" v-model="username" size="large" :prefix-icon="User" placeholder="输入管理员账号" autocomplete="username" required maxlength="96" />
      <label for="password">密码</label>
      <ElInput id="password" v-model="password" size="large" :prefix-icon="Lock" type="password" show-password placeholder="输入密码" autocomplete="current-password" required />
      <p v-if="error" role="alert">{{ error }}</p>
      <ElButton native-type="submit" type="primary" size="large" :loading="busy">登录</ElButton>
    </form>
  </main>

  <main v-else class="wrap workspace">
    <div class="heading">
      <div><h1>账号管理</h1>
        <div class="sync" :class="{ stale:directory.stale }">
          <ElIcon><WarningFilled v-if="directory.stale"/><CircleCheckFilled v-else/></ElIcon>
          <span>{{ sources.length }} 个上游账号</span><span>·</span>
          <span>{{ directory.updated ? (directory.stale ? '上次同步 ' : '已同步 ') + time(directory.updated) : '等待首次同步' }}</span>
        </div>
      </div>
      <ElButton type="primary" :icon="Plus" :disabled="busy" @click="edit('create')">新建账号</ElButton>
    </div>
    <div class="toolbar">
      <ElSegmented v-model="status" :options="filters" aria-label="账号状态" />
      <div class="search">
        <ElInput v-model="query" :prefix-icon="Search" clearable placeholder="搜索查看账号或上游账号" aria-label="搜索账号" />
        <Tool :icon="Refresh" label="刷新列表" :disabled="busy" :class="{spin:busy}" @click="run(load)" />
      </div>
    </div>
    <p v-if="error && !open" role="alert">{{ error }}</p>
    <table :aria-busy="busy">
      <thead><tr><th>查看账号</th><th>可查看的上游账号</th><th>创建时间</th><th>状态</th><th>操作</th></tr></thead>
      <tbody><tr v-for="v in rows" :key="v.name" :class="{disabled:v.disabled}">
        <td><div class="identity"><span class="initial" :class="'t'+(v.name.charCodeAt(0)%4)">{{ v.name[0].toUpperCase() }}</span><b :title="v.name">{{ v.name }}</b></div></td>
        <td class="scope">
          <span v-if="v.all" class="tag full">全部上游账号</span>
          <template v-else>
            <span v-for="id in v.ids.slice(0,2)" :key="id" class="tag" :title="sourceLabel(id)+' #'+id">{{ sourceLabel(id) }}</span>
            <button v-if="v.ids.length>2" class="tag" @click="edit('scope',v)">+{{ v.ids.length-2 }}</button>
          </template>
        </td>
        <td class="time">{{ time(v.created) }}</td>
        <td class="state"><ElSwitch :model-value="!v.disabled" :disabled="busy" :aria-label="(v.disabled?'启用 ':'停用 ')+v.name" @change="edit(v.disabled?'enable':'disable',v)" />{{ v.disabled?'停用':'启用' }}</td>
        <td><div class="actions">
          <Tool :icon="EditPen" label="编辑授权" @click="edit('scope',v)" />
          <Tool :icon="Key" label="重置密码" @click="edit('rotate',v)" />
          <Tool :icon="Monitor" label="强制下线" @click="edit('revoke',v)" />
          <Tool :icon="Delete" label="删除账号" class="danger" @click="edit('delete',v)" />
        </div></td>
      </tr></tbody>
    </table>
    <div v-if="!rows.length" class="empty">
      <ElIcon :size="32"><User /></ElIcon>
      <p>{{ viewers.length ? '没有匹配的账号' : '还没有查看账号' }}</p>
      <ElButton v-if="viewers.length" @click="query='';status='all'">清除筛选</ElButton>
      <ElButton v-else :icon="Plus" @click="edit('create')">新建账号</ElButton>
    </div>
    <footer><span>共 {{ filtered.length }} 个账号</span>
      <ElPagination v-model:current-page="page" :total="filtered.length" :page-size="size" :pager-count="5" layout="prev, pager, next" hide-on-single-page />
    </footer>
  </main>

  <ElDialog v-model="open" :title="secret?'查看账号凭据':actions[action]" width="460px" align-center
    :close-on-click-modal="false" :close-on-press-escape="!busy && !secret" :show-close="!busy && !secret" destroy-on-close
    @close="secret='';error=''">
    <template v-if="secret">
      <p class="notice">密码仅显示一次，关闭后无法再次查看。</p>
      <label>查看账号</label><b class="break">{{ name }}</b>
      <label>登录密码</label>
      <div class="credential"><code>{{ secret }}</code><Tool :icon="CopyDocument" label="复制密码" @click="copy" /></div>
    </template>
    <template v-else-if="editor">
      <label for="viewer-name">查看账号</label>
      <ElInput id="viewer-name" v-model="name" :disabled="action!=='create'" maxlength="96" placeholder="英文、数字或 @._+-" autocomplete="off" />
      <div class="scope-head"><b>可查看的上游账号</b><ElCheckbox v-model="all">全部（含未来新增）</ElCheckbox></div>
      <template v-if="!all">
        <ElInput v-model="sourceQuery" :prefix-icon="Search" clearable placeholder="搜索名称、平台或 ID" aria-label="搜索上游账号" />
        <ElCheckboxGroup v-model="ids" class="sources">
          <ElCheckbox v-for="s in choices" :key="s.id" :value="s.id"><span>{{ s.name }}</span><small>{{ s.platform }} #{{ s.id }}</small></ElCheckbox>
          <div v-if="!choices.length" class="unavailable">{{ sources.length || missing.length ? '没有匹配的上游账号' : '尚未采集到上游账号' }}</div>
        </ElCheckboxGroup>
        <small>已选择 {{ ids.length }} 个</small>
      </template>
    </template>
    <template v-else><p class="break">确定要对 <b>{{ name }}</b> 执行“{{ actions[action] }}”吗？</p><p>{{ warning }}</p></template>
    <p v-if="error" role="alert">{{ error }}</p>
    <template #footer>
      <ElButton v-if="secret" type="primary" :disabled="busy" @click="open=false">完成</ElButton>
      <template v-else>
        <ElButton :disabled="busy" @click="open=false">取消</ElButton>
        <ElButton :type="['delete','disable'].includes(action)?'danger':'primary'" :loading="busy" :disabled="editor && (!name.trim() || (!all && !ids.length))" @click="submit">
          {{ action==='create'?'创建账号':action==='scope'?'保存授权':actions[action] }}
        </ElButton>
      </template>
    </template>
  </ElDialog>
</template>
