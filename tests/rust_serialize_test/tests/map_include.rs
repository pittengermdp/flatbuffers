//! `map` and `set` entry types shared with an included schema, and entry types
//! of same-named types in two namespaces.

#[path = "../../rust_map_entry_base_generated.rs"]
pub mod rust_map_entry_base_generated;

#[path = "../../rust_map_include_test_generated.rs"]
pub mod rust_map_include_test_generated;

use flatbuffers::{FlatBufferBuilder, ForwardsUOffset, HashMap, HashSet, Vector};
use rust_map_entry_base_generated::map_entry::{__MapStringIntEntry, __SetIntEntry, BaseT};
use rust_map_include_test_generated::map_entry::{left, right, Assembly, AssemblyT};

fn assembly() -> AssemblyT {
    let counts = |name: &str| HashMap::from_iter([(name.to_string(), 7)]);
    AssemblyT {
        by_name: Some(counts("own")),
        ids: Some(HashSet::from_iter([3, 1, 2])),
        left: Some(HashMap::from_iter([(
            "l".to_string(),
            Box::new(left::PartT { width: 5 }),
        )])),
        right: Some(HashMap::from_iter([(
            "r".to_string(),
            Box::new(right::PartT {
                label: Some("hinge".to_string()),
            }),
        )])),
        shelf: Some(Box::new(right::ShelfT {
            by_name: Some(counts("shelf")),
        })),
        base: Some(Box::new(BaseT {
            by_name: Some(counts("base")),
            ids: Some(HashSet::from_iter([9])),
        })),
    }
}

#[test]
fn entry_tables_of_an_included_schema_are_shared() {
    let mut fbb = FlatBufferBuilder::new();
    let root = assembly().pack(&mut fbb);
    fbb.finish(root, None);
    let read = flatbuffers::root::<Assembly>(fbb.finished_data()).unwrap();

    // The types are written out: they only match if the including schema's
    // output names the entry tables the included schema declares.
    let by_name: Vector<'_, ForwardsUOffset<__MapStringIntEntry<'_>>> = read.by_name().unwrap();
    let ids: Vector<'_, ForwardsUOffset<__SetIntEntry<'_>>> = read.ids().unwrap();

    assert_eq!(by_name.get(0).key(), "own");
    assert_eq!(by_name.get(0).value(), 7);
    assert_eq!(
        ids.iter().map(|entry| entry.key()).collect::<Vec<_>>(),
        [1, 2, 3]
    );
}

#[test]
fn same_named_values_in_two_namespaces_keep_their_own_type() {
    let mut fbb = FlatBufferBuilder::new();
    let root = assembly().pack(&mut fbb);
    fbb.finish(root, None);
    let read = flatbuffers::root::<Assembly>(fbb.finished_data()).unwrap();

    let narrow: left::Part<'_> = read.left().unwrap().get(0).value().unwrap();
    let named: right::Part<'_> = read.right().unwrap().get(0).value().unwrap();

    assert_eq!(narrow.width(), 5);
    assert_eq!(named.label(), Some("hinge"));
    assert_eq!(read.unpack(), assembly());
}

#[test]
fn serializes_as_json_objects() {
    let json = serde_json::to_value(assembly()).unwrap();

    assert_eq!(json["right"]["r"]["label"], "hinge");
    assert_eq!(json["left"]["l"]["width"], 5);
    assert_eq!(json["base"]["by_name"]["base"], 7);
}
