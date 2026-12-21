package flatbuffers

import (
	"errors"
	"fmt"
	"math"
)

// The tails of the DiffBuffers errors. Each is wrapped with %w so that the full
// message keeps its wording and the cause can be matched with errors.Is.
var (
	errDiffNotInSchema = errors.New("not found in schema")
	errDiffTooShort    = errors.New("too short")
)

// DeltaKind indicates the type of change detected between two FlatBuffer
// payloads.
type DeltaKind int

const (
	// DeltaChanged means the field is present in both buffers but has different
	// values.
	DeltaChanged DeltaKind = iota
	// DeltaAdded means the field is present in buffer B but absent in buffer A.
	DeltaAdded
	// DeltaRemoved means the field is present in buffer A but absent in buffer B.
	DeltaRemoved
)

// FieldDelta represents a single field-level difference between two FlatBuffer
// payloads of the same root type.
//
// Path uses dot notation to express nested fields:
//   - A top-level field named "hp" becomes "hp".
//   - A nested table field "pos" with sub-field "x" becomes "pos.x".
//   - A vector element at index 2 of field "inventory" becomes "inventory[2]".
type FieldDelta struct {
	// Path is the dot-separated (and bracket-indexed for vectors) field path.
	Path string
	// Kind classifies the change as Changed, Added, or Removed.
	Kind DeltaKind
	// OldValue is the value read from buffer A; nil when Kind == DeltaAdded.
	OldValue any
	// NewValue is the value read from buffer B; nil when Kind == DeltaRemoved.
	NewValue any
}

// DiffBuffers compares two FlatBuffer payloads against a compiled binary schema
// and returns the field-level differences between them.  Both buffers must
// encode the same root table type named by typeName.
//
// schema is obtained by calling [LoadReflectionSchema] on a .bfbs file.
// typeName is the fully qualified FlatBuffers type name
// (e.g. "MyGame.Example.Monster").
// bufA and bufB are raw FlatBuffer data buffers (not schema buffers); each
// must start with a 4-byte root UOffsetT as produced by [Builder.FinishedBytes].
//
// The returned slice contains one [FieldDelta] per differing leaf value,
// ordered by schema field declaration order (depth-first for nested tables,
// element order for vectors).  An empty slice indicates the two buffers are
// semantically identical for all fields described by the schema.
//
// Limitations:
//   - Union fields are not compared; they are silently skipped.
//   - Vectors of nested tables are compared recursively up to min(lenA, lenB)
//     elements; extra elements in either buffer are reported as Added/Removed.
//   - Struct fields inside vectors are not yet supported and are skipped.
//
// Example usage for CDO configuration audit logging:
//
//	schema, err := flatbuffers.LoadReflectionSchema(bfbsBytes)
//	if err != nil { ... }
//
//	deltas, err := flatbuffers.DiffBuffers(schema, "Ln2.ControllerConfig", oldBuf, newBuf)
//	if err != nil { ... }
//	for _, d := range deltas {
//	    log.Printf("field %q: %v -> %v", d.Path, d.OldValue, d.NewValue)
//	}
func DiffBuffers(schema *ReflectionSchema, typeName string, bufA, bufB []byte) ([]FieldDelta, error) {
	obj := schema.ObjectByName(typeName)
	if obj == nil {
		return nil, fmt.Errorf("flatbuffers: type %q %w", typeName, errDiffNotInSchema)
	}

	if len(bufA) < SizeUOffsetT {
		return nil, fmt.Errorf("flatbuffers: bufA %w (%d bytes)", errDiffTooShort, len(bufA))
	}

	if len(bufB) < SizeUOffsetT {
		return nil, fmt.Errorf("flatbuffers: bufB %w (%d bytes)", errDiffTooShort, len(bufB))
	}

	rootPosA := int(GetUOffsetT(bufA))
	rootPosB := int(GetUOffsetT(bufB))

	var deltas []FieldDelta
	diffTable(bufA, rootPosA, bufB, rootPosB, obj, schema, "", &deltas)

	return deltas, nil
}

// diffTable compares two table instances (one from bufA at tablePosA and one
// from bufB at tablePosB) against the schema object obj, appending any
// discovered differences to *deltas.  prefix is the dot-separated path of
// parent fields, or "" for the root table.
func diffTable(
	bufA []byte, tablePosA int,
	bufB []byte, tablePosB int,
	obj *ReflectionObject,
	schema *ReflectionSchema,
	prefix string,
	deltas *[]FieldDelta,
) {
	for _, field := range obj.Fields() {
		ft := field.Type()
		if ft == nil {
			continue
		}

		path := joinPath(prefix, field.Name())

		switch ft.BaseType() {
		case ReflectionBaseTypeBool:
			diffBoolField(bufA, tablePosA, bufB, tablePosB, field, path, deltas)

		case ReflectionBaseTypeUType,
			ReflectionBaseTypeByte,
			ReflectionBaseTypeUByte,
			ReflectionBaseTypeShort,
			ReflectionBaseTypeUShort,
			ReflectionBaseTypeInt,
			ReflectionBaseTypeUInt,
			ReflectionBaseTypeLong,
			ReflectionBaseTypeULong:
			diffIntField(bufA, tablePosA, bufB, tablePosB, field, path, deltas)

		case ReflectionBaseTypeFloat, ReflectionBaseTypeDouble:
			diffFloatField(bufA, tablePosA, bufB, tablePosB, field, path, deltas)

		case ReflectionBaseTypeString:
			diffStringField(bufA, tablePosA, bufB, tablePosB, field, path, deltas)

		case ReflectionBaseTypeObj:
			diffObjField(bufA, tablePosA, bufB, tablePosB, field, ft, schema, path, deltas)

		case ReflectionBaseTypeVector, ReflectionBaseTypeVector64:
			diffVectorField(bufA, tablePosA, bufB, tablePosB, field, ft, schema, path, deltas)

		default:
			// Union and Array types are not compared.
		}
	}
}

// fieldAbsent returns true when the vtable entry for field is missing in buf at
// tablePos (i.e. the field was not written into the buffer).
func fieldAbsent(buf []byte, tablePos int, field *ReflectionField) bool {
	return resolveVtableEntry(buf, tablePos, field.Offset()) == 0
}

// scalarKind says how diffScalarField reads and compares one kind of scalar
// field: the reader, the schema default, and whether two values are the same.
type scalarKind[T any] struct {
	read       func(buf []byte, tablePos int, field *ReflectionField) (T, error)
	defaultVal T
	same       func(a, b T) bool
}

// nonDefault reads the field from buf and returns its value together with
// whether it was readable and differs from the schema default.
func (k scalarKind[T]) nonDefault(buf []byte, tablePos int, field *ReflectionField) (T, bool) {
	val, err := k.read(buf, tablePos, field)

	return val, err == nil && !k.same(val, k.defaultVal)
}

// changed reads the field from both buffers and returns both values together
// with whether both were readable and differ.
func (k scalarKind[T]) changed(
	bufA []byte, tablePosA int,
	bufB []byte, tablePosB int,
	field *ReflectionField,
) (valA, valB T, differ bool) {
	valA, errA := k.read(bufA, tablePosA, field)
	valB, errB := k.read(bufB, tablePosB, field)

	return valA, valB, errA == nil && errB == nil && !k.same(valA, valB)
}

// diffScalarField compares a scalar field between bufA and bufB. A field that
// is absent on one side is reported only when the other side differs from the
// schema default. A field that cannot be read is skipped.
func diffScalarField[T any](
	bufA []byte, tablePosA int,
	bufB []byte, tablePosB int,
	field *ReflectionField,
	path string,
	deltas *[]FieldDelta,
	kind scalarKind[T],
) {
	absentA := fieldAbsent(bufA, tablePosA, field)
	absentB := fieldAbsent(bufB, tablePosB, field)

	switch {
	case absentA && absentB:
		return
	case absentA:
		if val, ok := kind.nonDefault(bufB, tablePosB, field); ok {
			*deltas = append(*deltas, FieldDelta{Path: path, Kind: DeltaAdded, OldValue: nil, NewValue: val})
		}
	case absentB:
		if val, ok := kind.nonDefault(bufA, tablePosA, field); ok {
			*deltas = append(*deltas, FieldDelta{Path: path, Kind: DeltaRemoved, OldValue: val, NewValue: nil})
		}
	default:
		if valA, valB, differ := kind.changed(bufA, tablePosA, bufB, tablePosB, field); differ {
			*deltas = append(*deltas, FieldDelta{Path: path, Kind: DeltaChanged, OldValue: valA, NewValue: valB})
		}
	}
}

// sameComparable reports whether two comparable values are equal.
func sameComparable[T comparable](a, b T) bool { return a == b }

// sameFloat reports whether two floats are equal, treating NaN as equal to NaN
// (both are "not a number", so an uninitialised float field that is NaN in both
// buffers is not a difference).
func sameFloat(a, b float64) bool { return a == b || (math.IsNaN(a) && math.IsNaN(b)) }

// diffBoolField compares a bool field between bufA and bufB.
func diffBoolField(
	bufA []byte, tablePosA int,
	bufB []byte, tablePosB int,
	field *ReflectionField,
	path string,
	deltas *[]FieldDelta,
) {
	diffScalarField(bufA, tablePosA, bufB, tablePosB, field, path, deltas, scalarKind[bool]{
		read: GetFieldBool, defaultVal: field.DefaultInteger() != 0, same: sameComparable[bool],
	})
}

// diffIntField compares an integer field between bufA and bufB.
func diffIntField(
	bufA []byte, tablePosA int,
	bufB []byte, tablePosB int,
	field *ReflectionField,
	path string,
	deltas *[]FieldDelta,
) {
	diffScalarField(bufA, tablePosA, bufB, tablePosB, field, path, deltas, scalarKind[int64]{
		read: GetFieldInt, defaultVal: field.DefaultInteger(), same: sameComparable[int64],
	})
}

// diffFloatField compares a float/double field between bufA and bufB.
func diffFloatField(
	bufA []byte, tablePosA int,
	bufB []byte, tablePosB int,
	field *ReflectionField,
	path string,
	deltas *[]FieldDelta,
) {
	diffScalarField(bufA, tablePosA, bufB, tablePosB, field, path, deltas, scalarKind[float64]{
		read: GetFieldFloat, defaultVal: field.DefaultReal(), same: sameFloat,
	})
}

// diffStringField compares a string field between bufA and bufB.
func diffStringField(
	bufA []byte, tablePosA int,
	bufB []byte, tablePosB int,
	field *ReflectionField,
	path string,
	deltas *[]FieldDelta,
) {
	diffScalarField(bufA, tablePosA, bufB, tablePosB, field, path, deltas, scalarKind[string]{
		read: GetFieldString, defaultVal: "", same: sameComparable[string],
	})
}

// diffObjField handles a nested table/struct field.  For structs, the field
// offset points directly to the inline struct data; for tables, it is a
// relative offset to the child table.
func diffObjField(
	bufA []byte, tablePosA int,
	bufB []byte, tablePosB int,
	field *ReflectionField,
	ft *ReflectionType,
	schema *ReflectionSchema,
	path string,
	deltas *[]FieldDelta,
) {
	nested := nestedObject(schema, ft)
	if nested == nil {
		return
	}

	absentA := fieldAbsent(bufA, tablePosA, field)
	absentB := fieldAbsent(bufB, tablePosB, field)

	switch {
	case absentA && absentB:
		return
	case absentA || absentB:
		// Only one side has the field: report the whole object as added or
		// removed rather than enumerating its fields.
		appendPresence(deltas, path, absentA, objectMarker(nested))
	case nested.IsStruct():
		// Structs are inline; the vtable entry is a direct byte offset from tablePos.
		absA := int(resolveVtableEntry(bufA, tablePosA, field.Offset()))
		absB := int(resolveVtableEntry(bufB, tablePosB, field.Offset()))
		diffStructInline(bufA, absA, bufB, absB, nested, path, deltas)
	default:
		childPosA, okA := childTablePos(bufA, tablePosA, field)
		childPosB, okB := childTablePos(bufB, tablePosB, field)

		if okA && okB {
			diffTable(bufA, childPosA, bufB, childPosB, nested, schema, path, deltas)
		}
	}
}

// nestedObject returns the schema object a table-typed or vector-of-table
// field refers to, or nil when the index is outside the schema.
func nestedObject(schema *ReflectionSchema, ft *ReflectionType) *ReflectionObject {
	idx := ft.Index()
	if idx < 0 {
		return nil
	}

	objects := schema.Objects()
	if int(idx) >= len(objects) {
		return nil
	}

	return objects[idx]
}

// childTablePos follows the UOffset stored at the field's slot in the table at
// tablePos and returns the absolute position of the child table, or false when
// the slot or the child lies outside buf.
func childTablePos(buf []byte, tablePos int, field *ReflectionField) (int, bool) {
	abs := resolveVtableEntry(buf, tablePos, field.Offset())
	if int(abs)+SizeUOffsetT > len(buf) {
		return 0, false
	}

	pos := int(abs + GetUOffsetT(buf[abs:]))

	return pos, pos >= 0 && pos < len(buf)
}

// objectMarker is the placeholder value reported for a whole nested object.
func objectMarker(obj *ReflectionObject) string {
	if obj.IsStruct() {
		return "<struct>"
	}

	return "<table>"
}

// appendPresence records that a whole nested value exists only on one side:
// added when it is absent from bufA, removed when it is absent from bufB.
func appendPresence(deltas *[]FieldDelta, path string, absentA bool, marker string) {
	if absentA {
		*deltas = append(*deltas, FieldDelta{Path: path, Kind: DeltaAdded, OldValue: nil, NewValue: marker})
		return
	}

	*deltas = append(*deltas, FieldDelta{Path: path, Kind: DeltaRemoved, OldValue: marker, NewValue: nil})
}

// joinPath returns the dot-separated path of name below prefix.
func joinPath(prefix, name string) string {
	if prefix == "" {
		return name
	}

	return prefix + "." + name
}

// scalarCodec reads one fixed-size scalar the way the diff reports it: bool as
// bool, every integer widened to int64, every float widened to float64.
type scalarCodec struct {
	size   int
	decode func(b []byte) any
}

// scalarCodecs lists the inline scalar types that struct fields and vector
// elements are compared as. Other base types (unions, nested structs, arrays,
// strings) are handled elsewhere or not compared.
var scalarCodecs = map[ReflectionBaseType]scalarCodec{
	ReflectionBaseTypeBool:   {SizeBool, func(b []byte) any { return GetBool(b) }},
	ReflectionBaseTypeByte:   {SizeInt8, func(b []byte) any { return int64(GetInt8(b)) }},
	ReflectionBaseTypeUByte:  {SizeUint8, func(b []byte) any { return int64(GetUint8(b)) }},
	ReflectionBaseTypeShort:  {SizeInt16, func(b []byte) any { return int64(GetInt16(b)) }},
	ReflectionBaseTypeUShort: {SizeUint16, func(b []byte) any { return int64(GetUint16(b)) }},
	ReflectionBaseTypeInt:    {SizeInt32, func(b []byte) any { return int64(GetInt32(b)) }},
	ReflectionBaseTypeUInt:   {SizeUint32, func(b []byte) any { return int64(GetUint32(b)) }},
	ReflectionBaseTypeLong:   {SizeInt64, func(b []byte) any { return GetInt64(b) }},
	ReflectionBaseTypeULong:  {SizeUint64, func(b []byte) any { return int64(GetUint64(b)) }},
	ReflectionBaseTypeFloat:  {SizeFloat32, func(b []byte) any { return float64(GetFloat32(b)) }},
	ReflectionBaseTypeDouble: {SizeFloat64, func(b []byte) any { return GetFloat64(b) }},
}

// scalarEqual reports whether two decoded scalars are the same value; NaN
// compares equal to NaN.
func scalarEqual(a, b any) bool {
	if fa, isFloat := a.(float64); isFloat {
		fb, bothFloat := b.(float64)

		return bothFloat && sameFloat(fa, fb)
	}

	return a == b
}

// diffInlineScalar compares the scalar at posA in bufA with the one at posB in
// bufB, appending a DeltaChanged when they differ. A scalar that does not fit in
// its buffer is skipped.
func diffInlineScalar(
	bufA []byte, posA int,
	bufB []byte, posB int,
	codec scalarCodec,
	path string,
	deltas *[]FieldDelta,
) {
	if posA+codec.size > len(bufA) || posB+codec.size > len(bufB) {
		return
	}

	valA := codec.decode(bufA[posA:])

	valB := codec.decode(bufB[posB:])
	if !scalarEqual(valA, valB) {
		*deltas = append(*deltas, FieldDelta{Path: path, Kind: DeltaChanged, OldValue: valA, NewValue: valB})
	}
}

// diffStructInline compares two inline (non-table) structs field-by-field.
// posA and posB are the absolute byte positions of the struct data in their
// respective buffers.
func diffStructInline(
	bufA []byte, posA int,
	bufB []byte, posB int,
	obj *ReflectionObject,
	prefix string,
	deltas *[]FieldDelta,
) {
	byteSize := obj.ByteSize()
	if byteSize <= 0 {
		return
	}
	// Verify bounds before reading.
	if posA+byteSize > len(bufA) || posB+byteSize > len(bufB) {
		return
	}

	// Struct fields use their vtable offset as a direct byte offset from the
	// struct start (no vtable indirection for structs).
	for _, field := range obj.Fields() {
		ft := field.Type()
		fieldOffset := int(field.Offset())

		if ft == nil || fieldOffset == 0 {
			continue
		}

		if codec, ok := scalarCodecs[ft.BaseType()]; ok {
			diffInlineScalar(
				bufA, posA+fieldOffset, bufB, posB+fieldOffset,
				codec, joinPath(prefix, field.Name()), deltas,
			)
		}
	}
}

// vectorSpan is where a vector's elements start in a buffer and how many there are.
type vectorSpan struct {
	count int
	data  int
}

// readVectorSpan reads the vector stored in the field of the table at tablePos.
// An absent field is an empty vector. It returns false when the vector header
// lies outside buf.
func readVectorSpan(buf []byte, tablePos int, field *ReflectionField) (vectorSpan, bool) {
	abs := resolveVtableEntry(buf, tablePos, field.Offset())
	if abs == 0 {
		return vectorSpan{}, true
	}
	// abs points to a UOffset that leads to the vector header.
	if int(abs)+SizeUOffsetT > len(buf) {
		return vectorSpan{}, false
	}

	vecBase := abs + GetUOffsetT(buf[abs:])
	if int(vecBase)+SizeUOffsetT > len(buf) {
		return vectorSpan{}, false
	}

	return vectorSpan{
		count: int(GetUOffsetT(buf[vecBase:])),
		data:  int(vecBase) + SizeUOffsetT,
	}, true
}

// diffVectorField compares a vector field between bufA and bufB.
// Elements beyond min(lenA, lenB) are reported as Added or Removed.
// Supported element types: scalars, strings, and nested tables.
func diffVectorField(
	bufA []byte, tablePosA int,
	bufB []byte, tablePosB int,
	field *ReflectionField,
	ft *ReflectionType,
	schema *ReflectionSchema,
	path string,
	deltas *[]FieldDelta,
) {
	spanA, okA := readVectorSpan(bufA, tablePosA, field)
	spanB, okB := readVectorSpan(bufB, tablePosB, field)

	if !okA || !okB {
		return
	}

	minLen := min(spanB.count, spanA.count)

	// Compare element-by-element up to min length.
	for i := range minLen {
		diffVectorElement(bufA, spanA.data, bufB, spanB.data, i, ft, schema, fmt.Sprintf("%s[%d]", path, i), deltas)
	}

	// Extra elements in A are removed; extra elements in B are added.
	for i := minLen; i < spanA.count; i++ {
		*deltas = append(*deltas, FieldDelta{
			Path: fmt.Sprintf("%s[%d]", path, i), Kind: DeltaRemoved, OldValue: "<element>", NewValue: nil,
		})
	}

	for i := minLen; i < spanB.count; i++ {
		*deltas = append(*deltas, FieldDelta{
			Path: fmt.Sprintf("%s[%d]", path, i), Kind: DeltaAdded, OldValue: nil, NewValue: "<element>",
		})
	}
}

// diffVectorElement compares element i of two vectors whose data starts at
// dataA in bufA and dataB in bufB.
func diffVectorElement(
	bufA []byte, dataA int,
	bufB []byte, dataB int,
	i int,
	ft *ReflectionType,
	schema *ReflectionSchema,
	elemPath string,
	deltas *[]FieldDelta,
) {
	elemType := ft.Element()

	if codec, ok := scalarCodecs[elemType]; ok {
		diffInlineScalar(bufA, dataA+i*codec.size, bufB, dataB+i*codec.size, codec, elemPath, deltas)

		return
	}

	// Strings and tables are stored as a 4-byte UOffset slot.
	posA := dataA + i*SizeUOffsetT
	posB := dataB + i*SizeUOffsetT

	if posA+SizeUOffsetT > len(bufA) || posB+SizeUOffsetT > len(bufB) {
		return
	}

	switch elemType {
	case ReflectionBaseTypeString:
		tabA := Table{Bytes: bufA, Pos: UOffsetT(posA)}
		tabB := Table{Bytes: bufB, Pos: UOffsetT(posB)}
		valA := tabA.String(UOffsetT(posA))

		valB := tabB.String(UOffsetT(posB))
		if valA != valB {
			*deltas = append(*deltas, FieldDelta{Path: elemPath, Kind: DeltaChanged, OldValue: valA, NewValue: valB})
		}
	case ReflectionBaseTypeObj:
		diffTableElement(bufA, posA, bufB, posB, ft, schema, elemPath, deltas)
	default:
		// Other element types are not compared.
	}
}

// diffTableElement compares the child tables that the UOffset slots at posA and
// posB point to. The UOffset is relative to the slot position itself.
func diffTableElement(
	bufA []byte, posA int,
	bufB []byte, posB int,
	ft *ReflectionType,
	schema *ReflectionSchema,
	elemPath string,
	deltas *[]FieldDelta,
) {
	nested := nestedObject(schema, ft)
	if nested == nil {
		return
	}

	childPosA := posA + int(GetUOffsetT(bufA[posA:]))
	childPosB := posB + int(GetUOffsetT(bufB[posB:]))
	// Bounds-check: child table must lie within the buffer.
	if childPosA < 0 || childPosA >= len(bufA) || childPosB < 0 || childPosB >= len(bufB) {
		return
	}

	diffTable(bufA, childPosA, bufB, childPosB, nested, schema, elemPath, deltas)
}
