import { Monster, MonsterT } from "./monster.js";
export declare enum AnyAmbiguousAliases {
  NONE = 0,
  M1 = 1,
  M2 = 2,
  M3 = 3,
}
export declare function unionToAnyAmbiguousAliases(
  type: AnyAmbiguousAliases,
  accessor: (obj: Monster) => Monster | null,
): Monster | null;
export declare function unionListToAnyAmbiguousAliases(
  type: AnyAmbiguousAliases,
  accessor: (index: number, obj: Monster) => Monster | null,
  index: number,
): Monster | null;
export type AnyAmbiguousAliasesT =
  | {
      type: "NONE";
      value: null;
    }
  | {
      type: "M1";
      value: MonsterT;
    }
  | {
      type: "M2";
      value: MonsterT;
    }
  | {
      type: "M3";
      value: MonsterT;
    };
