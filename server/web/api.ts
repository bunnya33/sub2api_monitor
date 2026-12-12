export interface Viewer {
  name: string
  all: boolean
  ids: number[]
  disabled: boolean
  created: number
  revision: string
}
export interface Source { id: number; name: string; platform: string }
export interface Directory {
  admin: string
  viewers: Viewer[]
  sources: Source[]
  updated: number
  stale: boolean
  version: string
}
export class ApiError extends Error {
  constructor(message: string, readonly status: number) { super(message) }
}
export async function request<T>(route: string, data?: object): Promise<T> {
  const res = await fetch('/api/admin/' + route, {
    method: data ? 'POST' : 'GET',
    headers: data ? { 'Content-Type': 'application/json' } : {},
    body: data ? JSON.stringify(data) : undefined,
    signal: AbortSignal.timeout(15000),
    redirect: 'error'
  })
  const result = await res.json()
  if (!res.ok) throw new ApiError(result.message, res.status)
  return result as T
}
