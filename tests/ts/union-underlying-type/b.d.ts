import * as flatbuffers from "flatbuffers";
export declare class B implements flatbuffers.IUnpackableObject<BT> {
  bb: flatbuffers.ByteBuffer;
  bb_pos: number;
  __init(i: number, bb: flatbuffers.ByteBuffer): this;
  static getRootAsB(bb: flatbuffers.ByteBuffer, obj?: B): B;
  static getSizePrefixedRootAsB(bb: flatbuffers.ByteBuffer, obj?: B): B;
  b(): string | null;
  b(optionalEncoding: flatbuffers.Encoding): string | Uint8Array | null;
  static getFullyQualifiedName(): "UnionUnderlyingType.B";
  static startB(builder: flatbuffers.Builder): void;
  static addB(builder: flatbuffers.Builder, bOffset: flatbuffers.Offset): void;
  static endB(builder: flatbuffers.Builder): flatbuffers.Offset;
  static createB(
    builder: flatbuffers.Builder,
    bOffset: flatbuffers.Offset,
  ): flatbuffers.Offset;
  unpack(): BT;
  unpackTo(_o: BT): void;
  unpackFields(...fields: string[]): BT;
}
export declare class BT implements flatbuffers.IGeneratedObject {
  b: string | Uint8Array | null;
  constructor(b?: string | Uint8Array | null);
  pack(builder: flatbuffers.Builder): flatbuffers.Offset;
  clone(): BT;
  equals(other: BT): boolean;
}
export declare function verifyB(
  verifier: flatbuffers.Verifier,
  tablePos: number,
): void;
