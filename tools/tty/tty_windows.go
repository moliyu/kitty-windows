//go:build windows

// License: GPLv3
package tty

import (
	"fmt"
	"os"
	"sync"
	"time"
	"unsafe"

	"golang.org/x/sys/windows"
)

var (
	kernel32DLL            = windows.NewLazySystemDLL("kernel32.dll")
	procPeekConsoleInputW  = kernel32DLL.NewProc("PeekConsoleInputW")
	procReadConsoleInputW  = kernel32DLL.NewProc("ReadConsoleInputW")
)

type win32KeyEventRecord struct {
	EventType         uint16
	_pad              uint16
	KeyDown           int32
	RepeatCount       uint16
	VirtualKeyCode    uint16
	VirtualScanCode   uint16
	UnicodeChar       uint16
	ControlKeyState   uint32
}

const (
	TCSANOW   = 0
	TCSADRAIN = 1
	TCSAFLUSH = 2
)

type Winsize struct {
	Row    uint16
	Col    uint16
	Xpixel uint16
	Ypixel uint16
}

type Termios struct {
	InMode  uint32
	OutMode uint32
}

type TermiosOperation func(t *Termios)

type Term struct {
	inFile, outFile *os.File
	inHandle        windows.Handle
	outHandle       windows.Handle
	origInMode      uint32
	origOutMode     uint32
	states          []Termios
	closeHandles    bool
}

func IsTerminal(fd uintptr) bool {
	var mode uint32
	return windows.GetConsoleMode(windows.Handle(fd), &mode) == nil
}

func SetReadTimeout(d time.Duration) TermiosOperation {
	return func(t *Termios) {}
}

var SetBlockingRead TermiosOperation = SetReadTimeout(0)

var SetNoCanonical TermiosOperation = func(t *Termios) {
	t.InMode &^= windows.ENABLE_LINE_INPUT
}

var SetRaw TermiosOperation = func(t *Termios) {
	t.InMode &^= (windows.ENABLE_ECHO_INPUT | windows.ENABLE_LINE_INPUT | windows.ENABLE_PROCESSED_INPUT)
	t.InMode |= windows.ENABLE_VIRTUAL_TERMINAL_INPUT
	t.OutMode |= windows.ENABLE_PROCESSED_OUTPUT | windows.ENABLE_VIRTUAL_TERMINAL_PROCESSING | windows.DISABLE_NEWLINE_AUTO_RETURN
}

var SetNoEcho TermiosOperation = func(t *Termios) {
	t.InMode &^= windows.ENABLE_ECHO_INPUT
}

var SetReadPassword TermiosOperation = func(t *Termios) {
	t.InMode &^= (windows.ENABLE_ECHO_INPUT | windows.ENABLE_LINE_INPUT)
	t.InMode |= windows.ENABLE_PROCESSED_INPUT
}

func WrapTerm(fd int, name string, operations ...TermiosOperation) (*Term, error) {
	inH := windows.Handle(os.Stdin.Fd())
	outH := windows.Handle(os.Stdout.Fd())
	var inMode, outMode uint32
	_ = windows.GetConsoleMode(inH, &inMode)
	_ = windows.GetConsoleMode(outH, &outMode)
	self := &Term{
		inFile:      os.Stdin,
		outFile:     os.Stdout,
		inHandle:    inH,
		outHandle:   outH,
		origInMode:  inMode,
		origOutMode: outMode,
		states:      []Termios{{InMode: inMode, OutMode: outMode}},
	}
	if len(operations) > 0 {
		_ = self.ApplyOperations(TCSAFLUSH, operations...)
	}
	return self, nil
}

func OpenTerm(name string, operations ...TermiosOperation) (*Term, error) {
	inF, err := os.OpenFile("CONIN$", os.O_RDWR, 0)
	if err != nil {
		return WrapTerm(int(os.Stdin.Fd()), name, operations...)
	}
	outF, err := os.OpenFile("CONOUT$", os.O_RDWR, 0)
	if err != nil {
		inF.Close()
		return WrapTerm(int(os.Stdin.Fd()), name, operations...)
	}
	inH := windows.Handle(inF.Fd())
	outH := windows.Handle(outF.Fd())
	var inMode, outMode uint32
	_ = windows.GetConsoleMode(inH, &inMode)
	_ = windows.GetConsoleMode(outH, &outMode)
	self := &Term{
		inFile:       inF,
		outFile:      outF,
		inHandle:     inH,
		outHandle:    outH,
		origInMode:   inMode,
		origOutMode:  outMode,
		states:       []Termios{{InMode: inMode, OutMode: outMode}},
		closeHandles: true,
	}
	if len(operations) > 0 {
		_ = self.ApplyOperations(TCSAFLUSH, operations...)
	}
	return self, nil
}

func OpenControllingTerm(operations ...TermiosOperation) (*Term, error) {
	return OpenTerm("CONIN$", operations...)
}

func (self *Term) Fd() int {
	if self.inFile != nil {
		return int(self.inFile.Fd())
	}
	return -1
}

func (self *Term) Close() error {
	if !self.closeHandles {
		return nil
	}
	var err error
	if self.inFile != nil {
		err = self.inFile.Close()
		self.inFile = nil
	}
	if self.outFile != nil {
		if e2 := self.outFile.Close(); err == nil {
			err = e2
		}
		self.outFile = nil
	}
	return err
}

func (self *Term) WasEchoOnOriginally() bool {
	return self.origInMode&windows.ENABLE_ECHO_INPUT != 0
}

func (self *Term) Tcgetattr(ans *Termios) error {
	if ans == nil {
		return nil
	}
	_ = windows.GetConsoleMode(self.inHandle, &ans.InMode)
	_ = windows.GetConsoleMode(self.outHandle, &ans.OutMode)
	return nil
}

func (self *Term) Tcsetattr(when uintptr, ans *Termios) error {
	if ans == nil {
		return nil
	}
	_ = windows.SetConsoleMode(self.inHandle, ans.InMode)
	_ = windows.SetConsoleMode(self.outHandle, ans.OutMode)
	return nil
}

func (self *Term) ApplyOperations(when uintptr, operations ...TermiosOperation) error {
	var cur Termios
	_ = self.Tcgetattr(&cur)
	next := cur
	for _, op := range operations {
		if op != nil {
			op(&next)
		}
	}
	self.states = append(self.states, next)
	return self.Tcsetattr(when, &next)
}

func (self *Term) PopStateWhen(when uintptr) error {
	if len(self.states) > 1 {
		self.states = self.states[:len(self.states)-1]
	}
	cur := self.states[len(self.states)-1]
	return self.Tcsetattr(when, &cur)
}

func (self *Term) PopState() error {
	return self.PopStateWhen(TCSAFLUSH)
}

func (self *Term) RestoreWhen(when uintptr) error {
	orig := Termios{InMode: self.origInMode, OutMode: self.origOutMode}
	self.states = []Termios{orig}
	return self.Tcsetattr(when, &orig)
}

func (self *Term) Restore() error {
	return self.RestoreWhen(TCSAFLUSH)
}

func (self *Term) RestoreAndClose() error {
	err := self.Restore()
	if e2 := self.Close(); err == nil {
		err = e2
	}
	return err
}

func (self *Term) Suspend() (func() error, error) {
	var saved Termios
	_ = self.Tcgetattr(&saved)
	_ = self.Restore()
	return func() error {
		return self.Tcsetattr(TCSAFLUSH, &saved)
	}, nil
}

func (self *Term) SuspendAndRun(callback func() error) error {
	resume, err := self.Suspend()
	if err != nil {
		return err
	}
	defer func() { _ = resume() }()
	return callback()
}

func (self *Term) ReadWithTimeout(b []byte, d time.Duration) (int, error) {
	if self.inFile == nil {
		return 0, os.ErrClosed
	}
	if d > 0 {
		ms := uint32(d.Milliseconds())
		if ms == 0 {
			ms = 1
		}
		ev, err := windows.WaitForSingleObject(self.inHandle, ms)
		if err != nil {
			return 0, err
		}
		if ev == uint32(windows.WAIT_TIMEOUT) {
			return 0, nil
		}
	}
	// On Windows consoles (CONIN$), WaitForSingleObject wakes on non-character
	// events (FOCUS_EVENT, WINDOW_BUFFER_SIZE_EVENT, key-up KEY_EVENT, etc.),
	// after which ReadFile would block indefinitely waiting for a real character.
	// Drain non-character records first so ReadFile never blocks on shutdown.
	var rec win32KeyEventRecord
	var nread uint32
	r1, _, _ := procPeekConsoleInputW.Call(
		uintptr(self.inHandle),
		uintptr(unsafe.Pointer(&rec)),
		1,
		uintptr(unsafe.Pointer(&nread)),
	)
	if r1 != 0 {
		for nread > 0 {
			// KEY_EVENT == 0x0001 with bKeyDown != 0 and a non-zero UnicodeChar
			// means ReadFile is guaranteed to return immediately.
			if rec.EventType == 0x0001 && rec.KeyDown != 0 && rec.UnicodeChar != 0 {
				break
			}
			// Discard this non-character console record and peek the next one.
			var discarded uint32
			r2, _, _ := procReadConsoleInputW.Call(
				uintptr(self.inHandle),
				uintptr(unsafe.Pointer(&rec)),
				1,
				uintptr(unsafe.Pointer(&discarded)),
			)
			if r2 == 0 || discarded == 0 {
				return 0, nil
			}
			nread = 0
			r1, _, _ = procPeekConsoleInputW.Call(
				uintptr(self.inHandle),
				uintptr(unsafe.Pointer(&rec)),
				1,
				uintptr(unsafe.Pointer(&nread)),
			)
			if r1 == 0 {
				break
			}
		}
		if nread == 0 {
			return 0, nil
		}
	}
	return self.inFile.Read(b)
}

func (self *Term) Read(b []byte) (int, error) {
	if self.inFile == nil {
		return 0, os.ErrClosed
	}
	return self.inFile.Read(b)
}

func (self *Term) Write(b []byte) (int, error) {
	if self.outFile == nil {
		return 0, os.ErrClosed
	}
	return self.outFile.Write(b)
}

func (self *Term) WriteAll(b []byte) error {
	for len(b) > 0 {
		n, err := self.Write(b)
		if err != nil {
			return err
		}
		b = b[n:]
	}
	return nil
}

func (self *Term) WriteAllString(s string) error {
	return self.WriteAll([]byte(s))
}

func (self *Term) WriteString(b string) (int, error) {
	return self.Write([]byte(b))
}

func (self *Term) DebugPrintln(a ...any) {
	fmt.Fprintln(self.outFile, a...)
}

func GetSize(fd int) (*Winsize, error) {
	var info windows.ConsoleScreenBufferInfo
	h := windows.Handle(fd)
	if err := windows.GetConsoleScreenBufferInfo(h, &info); err != nil {
		if err2 := windows.GetConsoleScreenBufferInfo(windows.Handle(os.Stdout.Fd()), &info); err2 != nil {
			return &Winsize{Row: 24, Col: 80}, err
		}
	}
	return &Winsize{
		Col: uint16(info.Window.Right - info.Window.Left + 1),
		Row: uint16(info.Window.Bottom - info.Window.Top + 1),
	}, nil
}

func (self *Term) GetSize() (*Winsize, error) {
	return GetSize(int(self.outHandle))
}

func Ctermid() string { return "CONIN$" }

var KittyStdout = sync.OnceValue(func() *os.File {
	return os.Stdout
})

func DebugPrintln(a ...any) {
	fmt.Fprintln(os.Stderr, a...)
}

func ReadSingleByteFromTerminal() (byte, error) {
	t, err := OpenControllingTerm(SetRaw)
	if err != nil {
		return 0, err
	}
	defer t.RestoreAndClose()
	var buf [1]byte
	_, err = t.Read(buf[:])
	return buf[0], err
}
