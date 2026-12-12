package main

import (
	"crypto/pbkdf2"
	"crypto/rand"
	"crypto/sha256"
	"crypto/subtle"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"time"
)

const iterations = 600000

var usernamePattern = regexp.MustCompile("^[a-zA-Z0-9][a-zA-Z0-9@._+-]{0,95}$")

type viewer struct {
	Name       string
	Salt       string
	Hash       []byte
	IDs        []int
	All        bool
	Disabled   bool
	Generation string
	Created    int64
}

// Existing viewer files used the password salt as their session generation.
func (v viewer) generation() string {
	if v.Generation != "" {
		return v.Generation
	}
	return v.Salt
}

func (v viewer) allows(id int) bool {
	if v.All {
		return true
	}
	for _, n := range v.IDs {
		if id == n {
			return true
		}
	}
	return false
}

type store struct{ dir string }

func randomToken() string {
	b := make([]byte, 32)
	rand.Read(b)
	return base64.RawURLEncoding.EncodeToString(b)
}
func digest(s string) string {
	h := sha256.Sum256([]byte(s))
	return hex.EncodeToString(h[:])
}
func passwordHash(password, salt string) []byte {
	h, err := pbkdf2.Key(sha256.New, password, []byte(salt), iterations, 32)
	if err != nil {
		panic(err)
	}
	return h
}
func (s store) path(name string) string { return filepath.Join(s.dir, "viewer-"+digest(name)+".json") }
func (s store) viewer(name string) (v viewer, err error) {
	b, err := os.ReadFile(s.path(name))
	if err == nil {
		err = json.Unmarshal(b, &v)
	}
	if err == nil && (v.Name != name || v.Salt == "" || len(v.Hash) != 32) {
		err = errors.New("invalid viewer")
	}
	return
}
func (s store) viewers() ([]viewer, error) {
	files, err := os.ReadDir(s.dir)
	if err != nil {
		return nil, err
	}
	var list []viewer
	for _, f := range files {
		if !strings.HasPrefix(f.Name(), "viewer-") || !strings.HasSuffix(f.Name(), ".json") {
			continue
		}
		b, err := os.ReadFile(filepath.Join(s.dir, f.Name()))
		if err != nil {
			return nil, err
		}
		var v viewer
		if json.Unmarshal(b, &v) != nil || s.path(v.Name) != filepath.Join(s.dir, f.Name()) {
			return nil, errors.New("invalid viewer file")
		}
		list = append(list, v)
	}
	return list, nil
}
func (s store) put(path string, v any, replace bool) error {
	b, err := json.Marshal(v)
	if err != nil {
		return err
	}
	f, err := os.CreateTemp(s.dir, ".new-")
	if err != nil {
		return err
	}
	defer os.Remove(f.Name())
	_, err = f.Write(b)
	if closeErr := f.Close(); err == nil {
		err = closeErr
	}
	if err != nil {
		return err
	}
	if !replace {
		return os.Link(f.Name(), path)
	}
	return os.Rename(f.Name(), path)
}
func (s store) issue(name, scope string, replace bool) (string, error) {
	if !usernamePattern.MatchString(name) {
		return "", errors.New("账号须为 1～96 位英文、数字或 @._+-，以字母或数字开头")
	}
	v := viewer{Name: name, All: scope == "all", Created: time.Now().UnixMilli()}
	if !v.All {
		for _, part := range strings.Split(scope, ",") {
			n, err := strconv.ParseInt(strings.TrimSpace(part), 10, 32)
			if err != nil || n <= 0 {
				return "", errors.New("请明确指定 all 或逗号分隔的上游账号 ID")
			}
			if !v.allows(int(n)) {
				v.IDs = append(v.IDs, int(n))
			}
		}
	}
	if replace {
		old, err := s.viewer(name)
		if err != nil {
			return "", err
		}
		v.Disabled, v.Created = old.Disabled, old.Created
	}
	return s.savePassword(v, replace)
}
func (s store) savePassword(v viewer, replace bool) (string, error) {
	v.Salt, v.Generation = randomToken(), randomToken()
	password := randomToken()[:24]
	v.Hash = passwordHash(password, v.Salt)
	if err := s.put(s.path(v.Name), v, replace); err != nil {
		return "", err
	}
	return password, nil
}
func (s store) manage(args []string) error {
	if len(args) == 1 && args[0] == "list" {
		vs, err := s.viewers()
		if err != nil {
			return err
		}
		for _, v := range vs {
			scope := fmt.Sprint(v.IDs)
			if v.All {
				scope = "all"
			}
			state := "启用"
			if v.Disabled {
				state = "停用"
			}
			fmt.Printf("%s\t%s\t%s\n", v.Name, scope, state)
		}
		return nil
	}
	if len(args) == 2 && args[0] == "remove" {
		return os.Remove(s.path(args[1]))
	}
	if len(args) == 3 && (args[0] == "add" || args[0] == "rotate") {
		password, err := s.issue(args[1], args[2], args[0] == "rotate")
		if err != nil {
			return err
		}
		fmt.Printf("只读账号: %s\n可见账号: %s\n密码（仅本次显示）: %s\n", args[1], args[2], password)
		return nil
	}
	return errors.New("viewer list | add NAME all|ID,ID | rotate NAME all|ID,ID | remove NAME")
}

type session struct {
	Name, Generation string
	Until            int64
}

func (s store) sessionPath(token string) string {
	return filepath.Join(s.dir, "session-"+digest(token)+".json")
}
func (s store) login(name, password string) (string, error) {
	v, err := s.viewer(name)
	candidate := passwordHash(password, v.Salt)
	if err != nil || v.Disabled || subtle.ConstantTimeCompare(v.Hash, candidate) != 1 {
		return "", errors.New("invalid login")
	}
	t := randomToken()
	return t, s.put(s.sessionPath(t), session{v.Name, v.generation(), time.Now().Add(30 * 24 * time.Hour).Unix()}, false)
}
func (s store) authorize(token string) (viewer, bool) {
	if len(token) != 43 {
		return viewer{}, false
	}
	var a session
	b, err := os.ReadFile(s.sessionPath(token))
	if err != nil || json.Unmarshal(b, &a) != nil || a.Until <= time.Now().Unix() {
		return viewer{}, false
	}
	v, err := s.viewer(a.Name)
	return v, err == nil && !v.Disabled && v.generation() == a.Generation
}
func (s store) cleanSessions() {
	files, _ := os.ReadDir(s.dir)
	for _, f := range files {
		if !strings.HasPrefix(f.Name(), "session-") || !strings.HasSuffix(f.Name(), ".json") {
			continue
		}
		path := filepath.Join(s.dir, f.Name())
		b, err := os.ReadFile(path)
		var a session
		if err == nil && json.Unmarshal(b, &a) == nil && a.Until <= time.Now().Unix() {
			os.Remove(path)
		}
	}
}
