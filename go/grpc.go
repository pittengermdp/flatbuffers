package flatbuffers

import "errors"

var (
	// Codec implements gRPC-go Codec which is used to encode and decode messages.
	Codec = "flatbuffers"

	// ErrInsufficientData is returned when the data is too short to read the root UOffsetT.
	ErrInsufficientData = errors.New("insufficient data")

	// ErrInvalidRootOffset is returned when the root UOffsetT is out of bounds.
	ErrInvalidRootOffset = errors.New("invalid root offset")
)

// GRPCCodec is the gRPC codec for FlatBuffers messages.  It holds no state, so
// its methods are safe to call from concurrent goroutines.
type GRPCCodec struct{}

// Marshal returns the wire format of v.
func (GRPCCodec) Marshal(v any) ([]byte, error) {
	return v.(*Builder).FinishedBytes(), nil
}

// Unmarshal parses the wire format into v.
func (GRPCCodec) Unmarshal(data []byte, v any) error {
	// Need at least 4 bytes to read the root table offset (UOffsetT).
	// Vtable soffset_t and metadata are read later during field access.
	if len(data) < SizeUOffsetT {
		return ErrInsufficientData
	}

	off := GetUOffsetT(data)

	// The root UOffsetT must be within the data buffer
	// Compare in the unsigned domain to avoid signedness pitfalls
	if off > UOffsetT(len(data)-SizeUOffsetT) {
		return ErrInvalidRootOffset
	}

	v.(flatbuffersInit).Init(data, off)

	return nil
}

// String  old gRPC Codec interface func
func (GRPCCodec) String() string {
	return Codec
}

// Name returns the name of the Codec implementation. The returned string
// will be used as part of content type in transmission.  The result must be
// static; the result cannot change between calls.
//
// add Name() for ForceCodec interface
func (GRPCCodec) Name() string {
	return Codec
}

type flatbuffersInit interface {
	Init(data []byte, i UOffsetT)
}
