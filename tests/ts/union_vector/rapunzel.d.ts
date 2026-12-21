import * as flatbuffers from "flatbuffers";
export declare class Rapunzel implements flatbuffers.IUnpackableObject<RapunzelT> {
  bb: flatbuffers.ByteBuffer;
  bb_pos: number;
  __init(i: number, bb: flatbuffers.ByteBuffer): this;
  hairLength(): number;
  mutate_hair_length(value: number): boolean;
  static getFullyQualifiedName(): "Rapunzel";
  static sizeOf(): number;
  static createRapunzel(
    builder: flatbuffers.Builder,
    hair_length: number,
  ): flatbuffers.Offset;
  unpack(): RapunzelT;
  unpackTo(_o: RapunzelT): void;
}
export declare class RapunzelT implements flatbuffers.IGeneratedObject {
  hairLength: number;
  constructor(hairLength?: number);
  pack(builder: flatbuffers.Builder): flatbuffers.Offset;
  clone(): RapunzelT;
  equals(other: RapunzelT): boolean;
}
