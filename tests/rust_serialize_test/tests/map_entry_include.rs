//! `map` and `set` entry types shared with included schemas. The two included
//! schemas do not know of each other, and each has a value type called `Part`.

#[path = "../../map_entry_base_generated.rs"]
pub mod map_entry_base_generated;

#[path = "../../map_entry_sibling_generated.rs"]
pub mod map_entry_sibling_generated;

#[path = "../../map_entry_include_test_generated.rs"]
pub mod map_entry_include_test_generated;

use flatbuffers::{FlatBufferBuilder, ForwardsUOffset, HashMap, HashSet, Vector};
use map_entry_base_generated::map_entry::{
    __MapStringIntEntry, __MapStringMapEntryLeftPartEntry, __SetIntEntry, left, BaseT,
};
use map_entry_include_test_generated::map_entry::{Assembly, AssemblyT};
use map_entry_sibling_generated::map_entry::{__MapStringMapEntryRightPartEntry, right, SiblingT};

// `Shelf` belongs to the including schema, in the sibling's namespace.
use map_entry_include_test_generated::map_entry::right::ShelfT;

fn assembly() -> AssemblyT {
    let counts = |name: &str| HashMap::from_iter([(name.to_string(), 7)]);
    let narrow = || HashMap::from_iter([("l".to_string(), Box::new(left::PartT { width: 5 }))]);
    let named = || {
        let part = right::PartT {
            label: Some("hinge".to_string()),
        };
        HashMap::from_iter([("r".to_string(), Box::new(part))])
    };
    AssemblyT {
        by_name: Some(counts("own")),
        ids: Some(HashSet::from_iter([3, 1, 2])),
        left: Some(narrow()),
        right: Some(named()),
        shelf: Some(Box::new(ShelfT {
            by_name: Some(counts("shelf")),
        })),
        base: Some(Box::new(BaseT {
            by_name: Some(counts("base")),
            ids: Some(HashSet::from_iter([9])),
            parts: Some(narrow()),
        })),
        sibling: Some(Box::new(SiblingT {
            by_name: Some(counts("sibling")),
            ids: Some(HashSet::from_iter([8])),
            parts: Some(named()),
        })),
    }
}

#[test]
fn entry_tables_of_included_schemas_are_shared() {
    let mut fbb = FlatBufferBuilder::new();
    let root = assembly().pack(&mut fbb);
    fbb.finish(root, None);
    let read = flatbuffers::root::<Assembly>(fbb.finished_data()).unwrap();

    // The types are written out: they only match if the including schema's
    // output names the entry tables the included schemas declare.
    let by_name: Vector<'_, ForwardsUOffset<__MapStringIntEntry<'_>>> = read.by_name().unwrap();
    let ids: Vector<'_, ForwardsUOffset<__SetIntEntry<'_>>> = read.ids().unwrap();
    let narrow: Vector<'_, ForwardsUOffset<__MapStringMapEntryLeftPartEntry<'_>>> =
        read.left().unwrap();
    let named: Vector<'_, ForwardsUOffset<__MapStringMapEntryRightPartEntry<'_>>> =
        read.right().unwrap();

    assert_eq!(by_name.get(0).key(), "own");
    assert_eq!(by_name.get(0).value(), 7);
    assert_eq!(
        ids.iter().map(|entry| entry.key()).collect::<Vec<_>>(),
        [1, 2, 3]
    );
    assert_eq!(narrow.get(0).value().unwrap().width(), 5);
    assert_eq!(named.get(0).value().unwrap().label(), Some("hinge"));
    assert_eq!(read.unpack(), assembly());
}

#[test]
fn serializes_as_json_objects() {
    let json = serde_json::to_value(assembly()).unwrap();

    assert_eq!(json["right"]["r"]["label"], "hinge");
    assert_eq!(json["left"]["l"]["width"], 5);
    assert_eq!(json["sibling"]["by_name"]["sibling"], 7);
}
