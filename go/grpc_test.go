package flatbuffers

import (
	"bytes"
	"errors"
	"testing"
)

// grpcRecordedInit records what GRPCCodec.Unmarshal hands to Init.
type grpcRecordedInit struct {
	buf []byte
	pos UOffsetT
}

func (r *grpcRecordedInit) Init(buf []byte, pos UOffsetT) {
	r.buf = buf
	r.pos = pos
}

// grpcEmptyTable is a finished buffer holding one table without fields: the
// root offset (8), the vtable (size 4, object size 4) and the table, whose
// first word points back to its vtable.
var grpcEmptyTable = []byte{
	0x08, 0x00, 0x00, 0x00,
	0x04, 0x00, 0x04, 0x00,
	0x04, 0x00, 0x00, 0x00,
}

func TestGRPCCodecMarshal(t *testing.T) {
	b := NewBuilder(0)
	b.StartObject(0)
	b.Finish(b.EndObject())

	got, err := GRPCCodec{}.Marshal(b)
	if err != nil {
		t.Fatalf("Marshal(*Builder) error = %v, want nil", err)
	}

	if !bytes.Equal(got, grpcEmptyTable) {
		t.Errorf("Marshal(*Builder) = % x, want % x", got, grpcEmptyTable)
	}
}

func TestGRPCCodecMarshalWrongType(t *testing.T) {
	tests := []struct {
		name  string
		value any
		want  string
	}{
		{"nil", nil, "flatbuffers codec: value is not a *flatbuffers.Builder: <nil>"},
		{"int", 42, "flatbuffers codec: value is not a *flatbuffers.Builder: int"},
		{"string", "builder", "flatbuffers codec: value is not a *flatbuffers.Builder: string"},
		{"table", Table{}, "flatbuffers codec: value is not a *flatbuffers.Builder: flatbuffers.Table"},
	}

	for _, tc := range tests {
		t.Run(tc.name, func(t *testing.T) {
			got, err := GRPCCodec{}.Marshal(tc.value)
			if !errors.Is(err, errCodecNotBuilder) {
				t.Fatalf("Marshal(%v) error = %v, want one wrapping errCodecNotBuilder", tc.value, err)
			}

			if err.Error() != tc.want {
				t.Errorf("Marshal(%v) error text = %q, want %q", tc.value, err.Error(), tc.want)
			}

			if got != nil {
				t.Errorf("Marshal(%v) = % x, want no bytes", tc.value, got)
			}
		})
	}
}

func TestGRPCCodecUnmarshal(t *testing.T) {
	var got grpcRecordedInit

	if err := (GRPCCodec{}).Unmarshal(grpcEmptyTable, &got); err != nil {
		t.Fatalf("Unmarshal error = %v, want nil", err)
	}

	if !bytes.Equal(got.buf, grpcEmptyTable) {
		t.Errorf("Init buffer = % x, want % x", got.buf, grpcEmptyTable)
	}

	const wantRoot = UOffsetT(8)
	if got.pos != wantRoot {
		t.Errorf("Init position = %d, want %d", got.pos, wantRoot)
	}
}

func TestGRPCCodecUnmarshalRejects(t *testing.T) {
	tests := []struct {
		name  string
		data  []byte
		value any
		want  error
	}{
		{"short", []byte{0x08, 0x00, 0x00}, &grpcRecordedInit{}, ErrInsufficientData},
		{"root offset past the data", []byte{0x09, 0x00, 0x00, 0x00}, &grpcRecordedInit{}, ErrInvalidRootOffset},
		{"value that cannot be initialized", grpcEmptyTable, "a string", errCodecNotInitializer},
		{"nil value", grpcEmptyTable, nil, errCodecNotInitializer},
	}

	for _, tc := range tests {
		t.Run(tc.name, func(t *testing.T) {
			err := GRPCCodec{}.Unmarshal(tc.data, tc.value)
			if !errors.Is(err, tc.want) {
				t.Errorf("Unmarshal error = %v, want one wrapping %v", err, tc.want)
			}
		})
	}
}
