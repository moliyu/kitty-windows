//go:build windows

// License: GPLv3
package utils

import "time"

type Selector struct {
	read_fds, write_fds, err_fds map[int]bool
}

func CreateSelect(expected_number_of_fds int) *Selector {
	return &Selector{
		read_fds:  make(map[int]bool, expected_number_of_fds),
		write_fds: make(map[int]bool, expected_number_of_fds),
		err_fds:   make(map[int]bool, expected_number_of_fds),
	}
}

func (self *Selector) RegisterRead(fd int)    { self.read_fds[fd] = true }
func (self *Selector) RegisterWrite(fd int)   { self.write_fds[fd] = true }
func (self *Selector) RegisterError(fd int)   { self.err_fds[fd] = true }
func (self *Selector) UnRegisterRead(fd int)  { self.read_fds[fd] = false }
func (self *Selector) UnRegisterWrite(fd int) { self.write_fds[fd] = false }
func (self *Selector) UnRegisterError(fd int) { self.err_fds[fd] = false }

func (self *Selector) Wait(timeout time.Duration) (num_ready int, err error) {
	if timeout > 0 {
		time.Sleep(timeout)
	}
	return 0, nil
}

func (self *Selector) WaitForever() (num_ready int, err error) {
	return self.Wait(10 * time.Millisecond)
}

func (self *Selector) IsReadyToRead(fd int) bool  { return false }
func (self *Selector) IsReadyToWrite(fd int) bool { return false }
func (self *Selector) IsErrored(fd int) bool      { return false }

func (self *Selector) UnregisterAll() {
	self.read_fds = make(map[int]bool)
	self.write_fds = make(map[int]bool)
	self.err_fds = make(map[int]bool)
}
