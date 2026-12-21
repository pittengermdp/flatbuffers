import * as flatbuffers from "flatbuffers";
import { AT } from "./a.js";
import { ABC } from "./abc.js";
import { BT } from "./b.js";
import { CT } from "./c.js";
export declare class D implements flatbuffers.IUnpackableObject<DT> {
  bb: flatbuffers.ByteBuffer;
  bb_pos: number;
  __init(i: number, bb: flatbuffers.ByteBuffer): this;
  static getRootAsD(bb: flatbuffers.ByteBuffer, obj?: D): D;
  static getSizePrefixedRootAsD(bb: flatbuffers.ByteBuffer, obj?: D): D;
  testUnionType(): ABC;
  testUnion<T extends flatbuffers.Table>(obj: T): T | null;
  testVectorOfUnionType(index: number): ABC | null;
  testVectorOfUnionTypeLength(): number;
  testVectorOfUnionTypeArray(): Int32Array | null;
  testVectorOfUnion<T extends flatbuffers.Table>(
    index: number,
    obj: T,
  ): T | null;
  testVectorOfUnionLength(): number;
  static getFullyQualifiedName(): "UnionUnderlyingType.D";
  static startD(builder: flatbuffers.Builder): void;
  static addTestUnionType(
    builder: flatbuffers.Builder,
    testUnionType: ABC,
  ): void;
  static addTestUnion(
    builder: flatbuffers.Builder,
    testUnionOffset: flatbuffers.Offset,
  ): void;
  static addTestVectorOfUnionType(
    builder: flatbuffers.Builder,
    testVectorOfUnionTypeOffset: flatbuffers.Offset,
  ): void;
  static createTestVectorOfUnionTypeVector(
    builder: flatbuffers.Builder,
    data: ABC[],
  ): flatbuffers.Offset;
  static startTestVectorOfUnionTypeVector(
    builder: flatbuffers.Builder,
    numElems: number,
  ): void;
  static addTestVectorOfUnion(
    builder: flatbuffers.Builder,
    testVectorOfUnionOffset: flatbuffers.Offset,
  ): void;
  static createTestVectorOfUnionVector(
    builder: flatbuffers.Builder,
    data: flatbuffers.Offset[],
  ): flatbuffers.Offset;
  static startTestVectorOfUnionVector(
    builder: flatbuffers.Builder,
    numElems: number,
  ): void;
  static endD(builder: flatbuffers.Builder): flatbuffers.Offset;
  static createD(
    builder: flatbuffers.Builder,
    testUnionType: ABC,
    testUnionOffset: flatbuffers.Offset,
    testVectorOfUnionTypeOffset: flatbuffers.Offset,
    testVectorOfUnionOffset: flatbuffers.Offset,
  ): flatbuffers.Offset;
  unpack(): DT;
  unpackTo(_o: DT): void;
  unpackFields(...fields: string[]): DT;
}
export declare class DT implements flatbuffers.IGeneratedObject {
  testUnionType: ABC;
  testUnion: AT | BT | CT | null;
  testVectorOfUnionType: ABC[];
  testVectorOfUnion: (AT | BT | CT)[];
  constructor(
    testUnionType?: ABC,
    testUnion?: AT | BT | CT | null,
    testVectorOfUnionType?: ABC[],
    testVectorOfUnion?: (AT | BT | CT)[],
  );
  pack(builder: flatbuffers.Builder): flatbuffers.Offset;
  clone(): DT;
  equals(other: DT): boolean;
}
export declare function verifyD(
  verifier: flatbuffers.Verifier,
  tablePos: number,
): void;
