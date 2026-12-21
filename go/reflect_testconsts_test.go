package flatbuffers

// reflect_testconsts_test.go — string constants shared by the reflection test
// files.  goconst requires the repeated literals used across the reflect
// tests (the Monster field names, the Monster type name and the Color enum
// value names) to be defined once and referenced everywhere instead.

const (
	fieldNameName   = "name"
	fieldNameMana   = "mana"
	monsterTypeName = "MyGame.Example.Monster"

	colorRed   = "Red"
	colorGreen = "Green"
	colorBlue  = "Blue"
)
