//! `--rust-serialize` on fixed-size arrays longer than 32 elements.

#[path = "../../rust_serde_array_test_generated.rs"]
pub mod rust_serde_array_test_generated;

use rust_serde_array_test_generated::serde_array::{BigT, Holder, HolderT, Kind, PairT};

fn holder() -> HolderT {
    let mut big = BigT::default();
    for (index, value) in (0..).zip(big.ints.iter_mut()) {
        *value = index - 16;
    }
    for (index, value) in (0_u8..).zip(big.floats.iter_mut()) {
        *value = f32::from(index) / 4.0;
    }
    for (index, value) in (0..).zip(big.bools.iter_mut()) {
        let index: u32 = index;
        *value = index.is_multiple_of(3);
    }
    for (index, value) in (0..).zip(big.kinds.iter_mut()) {
        let index: u32 = index;
        *value = if index.is_multiple_of(2) {
            Kind::B
        } else {
            Kind::A
        };
    }
    for (index, value) in (0..).zip(big.pairs.iter_mut()) {
        *value = PairT {
            x: index,
            y: -index,
        };
    }
    for (index, value) in (0..).zip(big.small.iter_mut()) {
        *value = index;
    }
    HolderT { big: Some(big) }
}

fn packed(holder: &HolderT) -> Vec<u8> {
    let mut builder = flatbuffers::FlatBufferBuilder::new();
    let root = holder.pack(&mut builder);
    builder.finish_minimal(root);
    builder.finished_data().to_vec()
}

#[test]
fn long_arrays_round_trip_through_the_buffer() {
    let original = holder();
    let buffer = packed(&original);
    let read = flatbuffers::root::<Holder>(&buffer).unwrap();

    assert_eq!(read.unpack(), original);
}

#[test]
fn long_arrays_round_trip_through_serde() {
    let original = holder();
    let json = serde_json::to_string(&original).unwrap();

    assert_eq!(serde_json::from_str::<HolderT>(&json).unwrap(), original);
}

#[test]
fn object_and_table_serialize_alike() {
    let original = holder();
    let buffer = packed(&original);
    let read = flatbuffers::root::<Holder>(&buffer).unwrap();

    let from_table = serde_json::to_value(read).unwrap();
    let from_object = serde_json::to_value(&original).unwrap();

    assert_eq!(from_table["big"], from_object["big"]);
    assert_eq!(from_object["big"]["ints"].as_array().unwrap().len(), 33);
}

#[test]
fn a_wrong_element_count_is_an_error() {
    let json = serde_json::to_value(BigT::default()).unwrap();

    for len in [32, 34] {
        let mut wrong = json.clone();
        wrong["ints"] = serde_json::Value::from(vec![0; len]);
        assert!(
            serde_json::from_value::<BigT>(wrong.clone()).is_err(),
            "{len} elements from a value"
        );
        assert!(
            serde_json::from_str::<BigT>(&wrong.to_string()).is_err(),
            "{len} elements from text"
        );
    }
}
