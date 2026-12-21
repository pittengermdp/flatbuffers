import * as flatbuffers from "flatbuffers";
export declare class Ability implements flatbuffers.IUnpackableObject<AbilityT> {
  bb: flatbuffers.ByteBuffer;
  bb_pos: number;
  __init(i: number, bb: flatbuffers.ByteBuffer): this;
  id(): number;
  mutate_id(value: number): boolean;
  distance(): number;
  mutate_distance(value: number): boolean;
  static getFullyQualifiedName(): "MyGame.Example.Ability";
  static sizeOf(): number;
  static createAbility(
    builder: flatbuffers.Builder,
    id: number,
    distance: number,
  ): flatbuffers.Offset;
  unpack(): AbilityT;
  unpackTo(_o: AbilityT): void;
}
export declare class AbilityT implements flatbuffers.IGeneratedObject {
  id: number;
  distance: number;
  constructor(id?: number, distance?: number);
  pack(builder: flatbuffers.Builder): flatbuffers.Offset;
  clone(): AbilityT;
  equals(other: AbilityT): boolean;
}
