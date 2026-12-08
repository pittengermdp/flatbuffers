//! The object API of `map` and `set` fields.

#[path = "../../rust_map_set_test_generated.rs"]
pub mod rust_map_set_test_generated;

use flatbuffers::ordered_float::OrderedFloat;
use flatbuffers::{FlatBufferBuilder, HashMap, HashSet, WIPOffset};
use rust_map_set_test_generated::map_set::{
    __MapStringStringEntry, __MapUintStringEntry, __MapUintStringEntryArgs, Color, Config,
    ConfigArgs, ConfigT, DoorPanelT, Doors, DoorsT, PanelT, PointT, Side, SideDoor, StatsT,
};

// Enough keys, in no particular order, that an unsorted vector would show.
const WORDS: [&str; 6] = ["delta", "alpha", "foxtrot", "charlie", "echo", "bravo"];

fn strings<V>(value: impl Fn(&str) -> V) -> HashMap<String, V> {
    WORDS
        .iter()
        .map(|word| ((*word).to_string(), value(word)))
        .collect()
}

fn config() -> ConfigT {
    let length = |word: &str| i32::try_from(word.len()).unwrap();
    ConfigT {
        by_name: Some(strings(length)),
        names: Some(
            [(2, "two".to_string()), (1, "one".to_string())]
                .into_iter()
                .collect(),
        ),
        points: Some(strings(|word| PointT {
            x: length(word),
            y: -1,
        })),
        profiles: Some(strings(|word| {
            Box::new(StatsT {
                hp: length(word),
                strength: OrderedFloat(0.5),
            })
        })),
        colors: Some(
            [
                (Color::Blue, OrderedFloat(1.5)),
                (Color::Red, OrderedFloat(-2.0)),
            ]
            .into_iter()
            .collect(),
        ),
        kinds: Some([(9, Color::Green), (3, Color::Red)].into_iter().collect()),
        tags: Some(
            WORDS
                .iter()
                .map(ToString::to_string)
                .collect::<HashSet<_>>(),
        ),
        ids: Some([30, -10, 20].into_iter().collect()),
        labels: strings(str::to_uppercase),
    }
}

fn packed(config: &ConfigT) -> Vec<u8> {
    let mut builder = FlatBufferBuilder::new();
    let root = config.pack(&mut builder);
    builder.finish_minimal(root);
    builder.finished_data().to_vec()
}

#[test]
fn every_map_and_set_round_trips_through_the_buffer() {
    let original = config();
    let buffer = packed(&original);
    let read = flatbuffers::root::<Config>(&buffer).unwrap();

    assert_eq!(read.unpack(), original);
}

#[test]
fn entries_are_written_in_key_order() {
    let buffer = packed(&config());
    let read = flatbuffers::root::<Config>(&buffer).unwrap();
    let mut sorted = WORDS;
    sorted.sort_unstable();

    let by_name: Vec<&str> = read.by_name().unwrap().iter().map(|e| e.key()).collect();
    let tags: Vec<&str> = read.tags().unwrap().iter().map(|e| e.key()).collect();

    assert_eq!(by_name, sorted);
    assert_eq!(tags, sorted);
}

#[test]
fn every_map_and_set_round_trips_through_serde() {
    let original = config();
    let json = serde_json::to_string(&original).unwrap();

    assert_eq!(serde_json::from_str::<ConfigT>(&json).unwrap(), original);
}

#[test]
fn entries_that_camel_case_alike_stay_apart() {
    let original = DoorsT {
        by_side: Some(
            [(Side::Right, Box::new(DoorPanelT { height: 2 }))]
                .into_iter()
                .collect(),
        ),
        by_door: Some(
            [(SideDoor::Rear, Box::new(PanelT { width: 3 }))]
                .into_iter()
                .collect(),
        ),
    };
    let mut builder = FlatBufferBuilder::new();
    let root = original.pack(&mut builder);
    builder.finish_minimal(root);
    let read = flatbuffers::root::<Doors>(builder.finished_data()).unwrap();

    assert_eq!(read.unpack(), original);
}

#[test]
fn an_absent_string_value_unpacks_as_empty() {
    let mut builder = FlatBufferBuilder::new();
    let entry = __MapUintStringEntry::create(
        &mut builder,
        &__MapUintStringEntryArgs {
            key: 7,
            value: None,
        },
    );
    let names = builder.create_vector(&[entry]);
    let labels = builder.create_vector::<WIPOffset<__MapStringStringEntry>>(&[]);
    let root = Config::create(
        &mut builder,
        &ConfigArgs {
            names: Some(names),
            labels: Some(labels),
            ..ConfigArgs::default()
        },
    );
    builder.finish_minimal(root);
    let read = flatbuffers::root::<Config>(builder.finished_data()).unwrap();

    let expected: HashMap<u32, String> = [(7, String::new())].into_iter().collect();
    assert_eq!(read.unpack().names, Some(expected));
}
