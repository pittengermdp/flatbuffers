import * as flatbuffers from "flatbuffers";
export declare class HandFan implements flatbuffers.IUnpackableObject<HandFanT> {
  bb: flatbuffers.ByteBuffer;
  bb_pos: number;
  __init(i: number, bb: flatbuffers.ByteBuffer): this;
  static getRootAsHandFan(bb: flatbuffers.ByteBuffer, obj?: HandFan): HandFan;
  static getSizePrefixedRootAsHandFan(
    bb: flatbuffers.ByteBuffer,
    obj?: HandFan,
  ): HandFan;
  length(): number;
  mutate_length(value: number): boolean;
  static getFullyQualifiedName(): "HandFan";
  static startHandFan(builder: flatbuffers.Builder): void;
  static addLength(builder: flatbuffers.Builder, length: number): void;
  static endHandFan(builder: flatbuffers.Builder): flatbuffers.Offset;
  static createHandFan(
    builder: flatbuffers.Builder,
    length: number,
  ): flatbuffers.Offset;
  unpack(): HandFanT;
  unpackTo(_o: HandFanT): void;
  unpackFields(...fields: string[]): HandFanT;
}
export declare class HandFanT implements flatbuffers.IGeneratedObject {
  length: number;
  constructor(length?: number);
  pack(builder: flatbuffers.Builder): flatbuffers.Offset;
  clone(): HandFanT;
  equals(other: HandFanT): boolean;
}
export declare function verifyHandFan(
  verifier: flatbuffers.Verifier,
  tablePos: number,
): void;
