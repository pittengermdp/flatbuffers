module github.com/google/flatbuffers/grpc/examples/go/greeter/models

go 1.26.0

require (
	github.com/google/flatbuffers v23.5.26+incompatible
	google.golang.org/grpc v1.85.0
)

require (
	golang.org/x/net v0.60.0 // indirect
	golang.org/x/sys v0.48.0 // indirect
	golang.org/x/text v0.42.0 // indirect
	google.golang.org/genproto/googleapis/rpc v0.0.0-20260817212433-ac3dfec99bb1 // indirect
	google.golang.org/protobuf v1.36.12 // indirect
)

// Build against the runtime in this repository, as the other Go examples do.
replace github.com/google/flatbuffers => ../../../../..
