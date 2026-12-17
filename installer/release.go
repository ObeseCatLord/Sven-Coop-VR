package main

import (
	"archive/tar"
	"archive/zip"
	"bytes"
	"compress/gzip"
	"encoding/json"
	"fmt"
	"io"
	"net/http"
	"regexp"
	"runtime"
	"strconv"
	"strings"
	"time"
)

const repo = "ObeseCatLord/Sven-Coop-VR"
const maxArchive = 64 << 20

var client = &http.Client{Timeout: 45 * time.Second, CheckRedirect: func(r *http.Request, via []*http.Request) error {
	if r.URL.Scheme != "https" || len(via) > 5 {
		return fmt.Errorf("invalid release redirect")
	}
	return nil
}}

type archiveSpec struct{ file, root, dir string }

type asset struct {
	Name, Digest string
	Size         int64
}
type release struct {
	Tag    string `json:"tag_name"`
	Draft  bool
	Assets []asset
}

var tagPattern = regexp.MustCompile(`^v?([0-9]{1,8})\.([0-9]{1,8})\.([0-9]{1,8})(?:-preview\.([0-9]{1,8}))?$`)

func newer(a, b string) bool {
	x, y := tagPattern.FindStringSubmatch(a), tagPattern.FindStringSubmatch(b)
	if x == nil || y == nil {
		return false
	}
	for i := 1; i <= 4; i++ {
		if i == 4 && (x[i] == "" || y[i] == "") {
			return x[i] == "" && y[i] != ""
		}
		l, _ := strconv.Atoi(x[i])
		r, _ := strconv.Atoi(y[i])
		if l != r {
			return l > r
		}
	}
	return false
}

func fetch(url string, limit int64) ([]byte, error) {
	r, err := client.Get(url)
	if err != nil {
		return nil, err
	}
	defer r.Body.Close()
	if r.StatusCode != 200 {
		return nil, fmt.Errorf("GitHub returned %s", r.Status)
	}
	data, err := io.ReadAll(io.LimitReader(r.Body, limit+1))
	if int64(len(data)) > limit {
		return nil, fmt.Errorf("release response too large")
	}
	return data, err
}

func latest() (release, error) {
	data, err := fetch("https://api.github.com/repos/"+repo+"/releases?per_page=30", 4<<20)
	if err != nil {
		return release{}, err
	}
	var list []release
	if err = json.Unmarshal(data, &list); err != nil {
		return release{}, err
	}
	best := release{Tag: "v" + strings.TrimPrefix(version, "v")}
	for _, r := range list {
		if !r.Draft && strings.HasPrefix(r.Tag, "v") && newer(r.Tag, best.Tag) {
			best = r
		}
	}
	return best, nil
}

func (r release) download(name string) ([]byte, error) {
	for _, a := range r.Assets {
		if a.Name != name {
			continue
		}
		if a.Size <= 0 || a.Size > maxArchive || !strings.HasPrefix(a.Digest, "sha256:") {
			break
		}
		data, err := fetch("https://github.com/"+repo+"/releases/download/"+r.Tag+"/"+name, a.Size)
		if err != nil {
			return nil, err
		}
		if int64(len(data)) != a.Size || "sha256:"+digest(data) != a.Digest {
			return nil, fmt.Errorf("checksum mismatch for %s", name)
		}
		return data, nil
	}
	return nil, fmt.Errorf("missing verified release asset %s", name)
}

// Convert only the client files from the public manual archives. The normal
// installer checks paths, duplicate names and ownership again before writing.
func (r release) bundle() ([]byte, error) {
	var buf bytes.Buffer
	dst := zip.NewWriter(&buf)
	budget := int64(maxArchive)
	add := func(name string, size int64, reader io.Reader, executable bool) error {
		if !ownedName(name) || size < 0 || size > 32<<20 || size > budget || size == 0 {
			return fmt.Errorf("invalid package file %q", name)
		}
		budget -= size
		h := &zip.FileHeader{Name: name}
		h.SetMode(0644)
		if executable {
			h.SetMode(0755)
		}
		w, err := dst.CreateHeader(h)
		if err != nil {
			return err
		}
		n, err := io.Copy(w, io.LimitReader(reader, size+1))
		if err != nil {
			return err
		}
		if n != size {
			return fmt.Errorf("incorrect file size for %s", name)
		}
		return nil
	}
	if runtime.GOOS == "windows" {
		data, err := r.download("svenvr-windows-x86.zip")
		if err != nil {
			return nil, err
		}
		z, err := zip.NewReader(bytes.NewReader(data), int64(len(data)))
		if err != nil {
			return nil, err
		}
		for _, f := range z.File {
			if !strings.HasPrefix(f.Name, "SvenVR/") || !f.Mode().IsRegular() {
				return nil, fmt.Errorf("unexpected archive entry %s", f.Name)
			}
			name := strings.TrimPrefix(f.Name, "SvenVR/")
			switch name {
			case "SDL2.dll", "openxr_loader.dll", "svenvr_openvr_api.dll", "svenvr_xr_info.exe":
			case "install-windows.py":
				continue
			default:
				if name != "README.md" && !strings.HasSuffix(name, "LICENSE") {
					return nil, fmt.Errorf("unknown file %s", name)
				}
				name = "svenvr/" + name
			}
			stream, err := f.Open()
			if err != nil {
				return nil, err
			}
			err = add(name, int64(f.UncompressedSize64), stream, false)
			stream.Close()
			if err != nil {
				return nil, err
			}
		}
	} else {
		archives := []archiveSpec{{"svenvr-linux-i386.tar.gz", "svenvr/", "svenvr/"}}
		if runtime.GOARCH == "arm64" {
			archives = append(archives, archiveSpec{"svenvr-frame-probe-arm64-preview.tar.gz", "svenvr-frame-probe-arm64/", "svenvr/frame-arm64/"})
		}
		for _, a := range archives {
			data, err := r.download(a.file)
			if err != nil {
				return nil, err
			}
			gz, err := gzip.NewReader(bytes.NewReader(data))
			if err != nil {
				return nil, err
			}
			tr := tar.NewReader(io.LimitReader(gz, maxArchive+(1<<20)))
			for {
				h, err := tr.Next()
				if err == io.EOF {
					break
				}
				if err != nil {
					return nil, err
				}
				if h.Typeflag == tar.TypeDir {
					continue
				}
				if h.Typeflag != tar.TypeReg || !strings.HasPrefix(h.Name, a.root) {
					return nil, fmt.Errorf("invalid client archive entry %q", h.Name)
				}
				name := a.dir + strings.TrimPrefix(h.Name, a.root)
				if err = add(name, h.Size, tr, h.Mode&0111 != 0); err != nil {
					return nil, err
				}
			}
			gz.Close()
		}
	}
	if err := dst.Close(); err != nil {
		return nil, err
	}
	return buf.Bytes(), nil
}
