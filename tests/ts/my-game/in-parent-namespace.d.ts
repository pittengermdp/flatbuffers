import * as flatbuffers from "flatbuffers";
export declare class InParentNamespace implements flatbuffers.IUnpackableObject<InParentNamespaceT> {
  bb: flatbuffers.ByteBuffer;
  bb_pos: number;
  __init(i: number, bb: flatbuffers.ByteBuffer): this;
  static getRootAsInParentNamespace(
    bb: flatbuffers.ByteBuffer,
    obj?: InParentNamespace,
  ): InParentNamespace;
  static getSizePrefixedRootAsInParentNamespace(
    bb: flatbuffers.ByteBuffer,
    obj?: InParentNamespace,
  ): InParentNamespace;
  static getFullyQualifiedName(): "MyGame.InParentNamespace";
  static startInParentNamespace(builder: flatbuffers.Builder): void;
  static endInParentNamespace(builder: flatbuffers.Builder): flatbuffers.Offset;
  static createInParentNamespace(
    builder: flatbuffers.Builder,
  ): flatbuffers.Offset;
  serialize(): Uint8Array;
  static deserialize(buffer: Uint8Array): InParentNamespace;
  unpack(): InParentNamespaceT;
  unpackTo(_o: InParentNamespaceT): void;
  unpackFields(...fields: string[]): InParentNamespaceT;
}
export declare class InParentNamespaceT
  implements flatbuffers.IGeneratedObject
{
  constructor();
  pack(builder: flatbuffers.Builder): flatbuffers.Offset;
  clone(): InParentNamespaceT;
  equals(other: InParentNamespaceT): boolean;
}
export declare function verifyInParentNamespace(
  verifier: flatbuffers.Verifier,
  tablePos: number,
): void;
