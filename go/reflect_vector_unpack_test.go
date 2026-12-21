package flatbuffers

import (
	"reflect"
	"testing"
)

// unpackVectorIntegerCases gives, for each integer element type of a vector,
// literal little-endian bytes and what they read as.
var unpackVectorIntegerCases = []struct {
	name  string
	elem  ReflectionBaseType
	bytes []byte
	want  []any
}{
	{
		name:  "bool",
		elem:  ReflectionBaseTypeBool,
		bytes: []byte{0, 1, 2},
		want:  []any{false, true, true},
	},
	{
		name:  "byte",
		elem:  ReflectionBaseTypeByte,
		bytes: []byte{0x00, 0x7f, 0x80, 0xff},
		want:  []any{int64(0), int64(127), int64(-128), int64(-1)},
	},
	{
		name:  "ubyte",
		elem:  ReflectionBaseTypeUByte,
		bytes: []byte{0x00, 0x7f, 0x80, 0xff},
		want:  []any{int64(0), int64(127), int64(128), int64(255)},
	},
	{
		name:  "short",
		elem:  ReflectionBaseTypeShort,
		bytes: []byte{0x01, 0x00, 0xff, 0x7f, 0x00, 0x80, 0xff, 0xff},
		want:  []any{int64(1), int64(32767), int64(-32768), int64(-1)},
	},
	{
		name:  "ushort",
		elem:  ReflectionBaseTypeUShort,
		bytes: []byte{0x01, 0x00, 0xff, 0x7f, 0x00, 0x80, 0xff, 0xff},
		want:  []any{int64(1), int64(32767), int64(32768), int64(65535)},
	},
	{
		name:  "int",
		elem:  ReflectionBaseTypeInt,
		bytes: []byte{0x01, 0, 0, 0, 0xff, 0xff, 0xff, 0x7f, 0, 0, 0, 0x80, 0xff, 0xff, 0xff, 0xff},
		want:  []any{int64(1), int64(2147483647), int64(-2147483648), int64(-1)},
	},
	{
		name:  "uint",
		elem:  ReflectionBaseTypeUInt,
		bytes: []byte{0x01, 0, 0, 0, 0xff, 0xff, 0xff, 0x7f, 0, 0, 0, 0x80, 0xff, 0xff, 0xff, 0xff},
		want:  []any{int64(1), int64(2147483647), int64(2147483648), int64(4294967295)},
	},
	{
		name:  "long",
		elem:  ReflectionBaseTypeLong,
		bytes: []byte{0x01, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff},
		want:  []any{int64(1), int64(-1)},
	},
	{
		name:  "ulong",
		elem:  ReflectionBaseTypeULong,
		bytes: []byte{0x01, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff},
		want:  []any{int64(1), int64(-1)},
	},
}

// TestUnpackVectorIntegers pins what each integer element type of a vector
// reads as.
func TestUnpackVectorIntegers(t *testing.T) {
	t.Parallel()

	for _, test := range unpackVectorIntegerCases {
		t.Run(test.name, func(t *testing.T) {
			t.Parallel()

			// Two bytes of leading data check that dataStart is honoured.
			buf := append([]byte{0xaa, 0xbb}, test.bytes...)

			got := unpackVectorIntegers(buf, 2, len(test.want), test.elem, nil)
			if !reflect.DeepEqual(got, test.want) {
				t.Fatalf("got %#v, want %#v", got, test.want)
			}
		})
	}
}

// TestUnpackVectorIntegersOtherTypes checks that a type that is not an integer
// leaves the result as it was.
func TestUnpackVectorIntegersOtherTypes(t *testing.T) {
	t.Parallel()

	prior := []any{int64(7)}

	got := unpackVectorIntegers([]byte{1, 2, 3, 4}, 0, 1, ReflectionBaseTypeFloat, prior)
	if !reflect.DeepEqual(got, prior) {
		t.Fatalf("got %#v, want %#v", got, prior)
	}
}
