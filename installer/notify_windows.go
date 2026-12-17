package main

import (
	"syscall"
	"unsafe"
)

func interactive() bool { return true }
func notify(message string, failed bool) {
	text, _ := syscall.UTF16PtrFromString(message)
	title, _ := syscall.UTF16PtrFromString("Sven Co-op VR")
	icon := uintptr(0x40)
	if failed {
		icon = 0x10
	}
	syscall.NewLazyDLL("user32.dll").NewProc("MessageBoxW").Call(0, uintptr(unsafe.Pointer(text)), uintptr(unsafe.Pointer(title)), icon)
}
