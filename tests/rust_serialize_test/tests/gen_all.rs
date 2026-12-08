//! Single-file `--gen-all` output holds the included definitions itself, so it
//! has to compile on its own.

#[path = "../../rust_gen_all_test_generated.rs"]
pub mod rust_gen_all_test_generated;

use rust_gen_all_test_generated::gen_all::app::{Root, RootT};
use rust_gen_all_test_generated::gen_all::shared::{ChoiceT, LeafT, Mode, PointT};

#[test]
fn included_definitions_round_trip() {
    let leaf = |name: &str, mode: Mode| LeafT {
        name: Some(name.to_string()),
        mode,
        at: Some(PointT { x: 1, y: -2 }),
    };
    let original = RootT {
        leaf: Some(Box::new(leaf("one", Mode::On))),
        leaves: Some(vec![leaf("two", Mode::Off), leaf("three", Mode::On)]),
        mode: Mode::Off,
        at: Some(PointT { x: 3, y: 4 }),
        choice: ChoiceT::Leaf(Box::new(leaf("four", Mode::On))),
    };

    let mut builder = flatbuffers::FlatBufferBuilder::new();
    let root = original.pack(&mut builder);
    builder.finish_minimal(root);
    let read = flatbuffers::root::<Root>(builder.finished_data()).unwrap();

    assert_eq!(read.unpack(), original);
}
