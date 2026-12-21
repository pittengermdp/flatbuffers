package flatbuffers

import (
	"bytes"
	"testing"
)

// zeroCaseName names the all-zero case shared by the encoding tables.
const zeroCaseName = "zero"

func TestUint16Encoding(t *testing.T) {
	t.Parallel()

	tests := []struct {
		name  string
		value uint16
		buf   []byte
	}{
		{
			name:  zeroCaseName,
			value: 0x0000,
			buf:   []byte{0x00, 0x00},
		},
		{
			name:  "0x0201",
			value: 0x0201,
			buf:   []byte{0x01, 0x02},
		},
	}

	for _, tt := range tests {
		t.Run(tt.name, func(t *testing.T) {
			t.Parallel()

			if got := GetUint16(tt.buf); got != tt.value {
				t.Fatalf("GetUint16(% x) = %d, want %d", tt.buf, got, tt.value)
			}

			out := make([]byte, len(tt.buf))
			WriteUint16(out, tt.value)

			if !bytes.Equal(out, tt.buf) {
				t.Fatalf("WriteUint16 wrote % x, want % x", out, tt.buf)
			}
		})
	}
}

func TestUint32Encoding(t *testing.T) {
	t.Parallel()

	tests := []struct {
		name  string
		value uint32
		buf   []byte
	}{
		{
			name:  zeroCaseName,
			value: 0x00000000,
			buf:   []byte{0x00, 0x00, 0x00, 0x00},
		},
		{
			name:  "0x04030201",
			value: 0x04030201,
			buf:   []byte{0x01, 0x02, 0x03, 0x04},
		},
	}

	for _, tt := range tests {
		t.Run(tt.name, func(t *testing.T) {
			t.Parallel()

			if got := GetUint32(tt.buf); got != tt.value {
				t.Fatalf("GetUint32(% x) = %d, want %d", tt.buf, got, tt.value)
			}

			out := make([]byte, len(tt.buf))
			WriteUint32(out, tt.value)

			if !bytes.Equal(out, tt.buf) {
				t.Fatalf("WriteUint32 wrote % x, want % x", out, tt.buf)
			}
		})
	}
}

func TestUint64Encoding(t *testing.T) {
	t.Parallel()

	tests := []struct {
		name  string
		value uint64
		buf   []byte
	}{
		{
			name:  zeroCaseName,
			value: 0x0000000000000000,
			buf:   []byte{0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
		},
		{
			name:  "0x0807060504030201",
			value: 0x0807060504030201,
			buf:   []byte{0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08},
		},
	}

	for _, tt := range tests {
		t.Run(tt.name, func(t *testing.T) {
			t.Parallel()

			if got := GetUint64(tt.buf); got != tt.value {
				t.Fatalf("GetUint64(% x) = %d, want %d", tt.buf, got, tt.value)
			}

			out := make([]byte, len(tt.buf))
			WriteUint64(out, tt.value)

			if !bytes.Equal(out, tt.buf) {
				t.Fatalf("WriteUint64 wrote % x, want % x", out, tt.buf)
			}
		})
	}
}

func TestInt16Encoding(t *testing.T) {
	t.Parallel()

	tests := []struct {
		name  string
		value int16
		buf   []byte
	}{
		{
			name:  zeroCaseName,
			value: 0,
			buf:   []byte{0x00, 0x00},
		},
		{
			name:  "-2",
			value: -2,
			buf:   []byte{0xFE, 0xFF},
		},
	}

	for _, tt := range tests {
		t.Run(tt.name, func(t *testing.T) {
			t.Parallel()

			if got := GetInt16(tt.buf); got != tt.value {
				t.Fatalf("GetInt16(% x) = %d, want %d", tt.buf, got, tt.value)
			}

			out := make([]byte, len(tt.buf))
			WriteInt16(out, tt.value)

			if !bytes.Equal(out, tt.buf) {
				t.Fatalf("WriteInt16 wrote % x, want % x", out, tt.buf)
			}
		})
	}
}

func TestInt32Encoding(t *testing.T) {
	t.Parallel()

	tests := []struct {
		name  string
		value int32
		buf   []byte
	}{
		{
			name:  zeroCaseName,
			value: 0,
			buf:   []byte{0x00, 0x00, 0x00, 0x00},
		},
		{
			name:  "-2",
			value: -2,
			buf:   []byte{0xFE, 0xFF, 0xFF, 0xFF},
		},
	}

	for _, tt := range tests {
		t.Run(tt.name, func(t *testing.T) {
			t.Parallel()

			if got := GetInt32(tt.buf); got != tt.value {
				t.Fatalf("GetInt32(% x) = %d, want %d", tt.buf, got, tt.value)
			}

			out := make([]byte, len(tt.buf))
			WriteInt32(out, tt.value)

			if !bytes.Equal(out, tt.buf) {
				t.Fatalf("WriteInt32 wrote % x, want % x", out, tt.buf)
			}
		})
	}
}

func TestInt64Encoding(t *testing.T) {
	t.Parallel()

	tests := []struct {
		name  string
		value int64
		buf   []byte
	}{
		{
			name:  zeroCaseName,
			value: 0,
			buf:   []byte{0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00},
		},
		{
			name:  "-2",
			value: -2,
			buf:   []byte{0xFE, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF},
		},
	}

	for _, tt := range tests {
		t.Run(tt.name, func(t *testing.T) {
			t.Parallel()

			if got := GetInt64(tt.buf); got != tt.value {
				t.Fatalf("GetInt64(% x) = %d, want %d", tt.buf, got, tt.value)
			}

			out := make([]byte, len(tt.buf))
			WriteInt64(out, tt.value)

			if !bytes.Equal(out, tt.buf) {
				t.Fatalf("WriteInt64 wrote % x, want % x", out, tt.buf)
			}
		})
	}
}

func TestShortBufferPanics(t *testing.T) {
	t.Parallel()

	short := []byte{0x01}

	tests := []struct {
		name string
		fn   func()
	}{
		{
			name: "GetUint16",
			fn: func() {
				_ = GetUint16(short)
			},
		},
		{
			name: "GetUint32",
			fn: func() {
				_ = GetUint32(short)
			},
		},
		{
			name: "GetUint64",
			fn: func() {
				_ = GetUint64(short)
			},
		},
		{
			name: "WriteUint16",
			fn: func() {
				WriteUint16(short, 1)
			},
		},
	}

	for _, tt := range tests {
		t.Run(tt.name, func(t *testing.T) {
			t.Parallel()

			defer func() {
				if recover() == nil {
					t.Errorf("%s did not panic on a one-byte buffer", tt.name)
				}
			}()

			tt.fn()
		})
	}
}
