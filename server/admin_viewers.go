package main

import (
	"encoding/json"
	"log"
	"net/http"
	"os"
	"slices"
	"strings"
	"time"
)

type viewerInfo struct {
	Name     string `json:"name"`
	IDs      []int  `json:"ids"`
	All      bool   `json:"all"`
	Disabled bool   `json:"disabled"`
	Created  int64  `json:"created"`
	Revision string `json:"revision"`
}

func info(v viewer) viewerInfo {
	b, _ := json.Marshal(v)
	return viewerInfo{v.Name, append([]int{}, v.IDs...), v.All, v.Disabled, v.Created, digest(string(b))}
}

type sourceInfo struct {
	ID       int    `json:"id"`
	Name     string `json:"name"`
	Platform string `json:"platform"`
}

func (a *adminServer) list(w http.ResponseWriter, _ *http.Request, user administrator) {
	vs, err := a.store.viewers()
	if err != nil {
		fail(w, 500, "查看账号读取失败")
		return
	}
	list := make([]viewerInfo, 0, len(vs))
	for _, v := range vs {
		list = append(list, info(v))
	}
	slices.SortFunc(list, func(x, y viewerInfo) int { return strings.Compare(x.Name, y.Name) })
	snap, _ := a.feed.read()
	sources := make([]sourceInfo, 0, len(snap.Accounts))
	for _, s := range snap.Accounts {
		sources = append(sources, sourceInfo{s.ID, s.Name, s.Platform})
	}
	respond(w, 200, map[string]any{"admin": user.Name, "viewers": list, "sources": sources, "updated": snap.Updated, "stale": snap.Stale, "version": version})
}

type adminAction struct {
	Action   string
	Name     string
	IDs      []int
	All      bool
	Revision string
}

func (a *adminServer) change(w http.ResponseWriter, r *http.Request, user administrator) {
	var in adminAction
	if !readJSON(w, r, 128<<10, &in) {
		return
	}
	if !usernamePattern.MatchString(in.Name) {
		fail(w, 400, "账号须为 1～96 位英文、数字或 @._+-，以字母或数字开头")
		return
	}
	v, err := a.store.viewer(in.Name)
	if in.Action == "create" {
		if err == nil {
			fail(w, 409, "查看账号已存在")
			return
		}
		if !os.IsNotExist(err) {
			fail(w, 500, "读取查看账号失败")
			return
		}
		v = viewer{Name: in.Name, Created: time.Now().UnixMilli()}
	} else {
		if os.IsNotExist(err) {
			fail(w, 404, "该账号已删除，请刷新列表")
			return
		}
		if err != nil {
			fail(w, 500, "读取查看账号失败")
			return
		}
		if info(v).Revision != in.Revision {
			fail(w, 409, "账号已变更，请刷新列表后重试")
			return
		}
	}
	if in.Action == "create" || in.Action == "scope" {
		if in.All == (len(in.IDs) > 0) {
			fail(w, 400, "请指定全部或至少一个上游账号")
			return
		}
		snap, _ := a.feed.read()
		// Permit keeping an existing, temporarily unavailable ID, but never grant a guessed ID.
		allowed := make(map[int]bool, len(snap.Accounts))
		for _, s := range snap.Accounts {
			allowed[s.ID] = true
		}
		for _, id := range v.IDs {
			allowed[id] = true
		}
		for _, id := range in.IDs {
			if id <= 0 || !allowed[id] {
				fail(w, 400, "存在不可用的上游账号，请刷新列表")
				return
			}
		}
		slices.Sort(in.IDs)
		v.All, v.IDs = in.All, slices.Compact(in.IDs)
	}
	result := map[string]any{"ok": true}
	switch in.Action {
	case "create", "rotate":
		var password string
		password, err = a.store.savePassword(v, in.Action == "rotate")
		result["password"] = password
	case "disable", "enable", "scope", "revoke":
		if in.Action != "scope" {
			if in.Action != "revoke" {
				v.Disabled = in.Action == "disable"
			}
			v.Generation = randomToken()
		}
		err = a.store.put(a.store.path(v.Name), v, true)
	case "delete":
		err = os.Remove(a.store.path(v.Name))
	default:
		fail(w, 400, "未知操作")
		return
	}
	if err != nil {
		if os.IsExist(err) {
			fail(w, 409, "查看账号已存在")
			return
		}
		fail(w, 500, "保存失败，请检查服务器数据目录")
		return
	}
	log.Printf("管理员 %s 操作 %s 目标 %s", user.Name, in.Action, v.Name)
	if in.Action != "create" {
		a.feed.permissionsChanged()
	}
	respond(w, 200, result)
}
