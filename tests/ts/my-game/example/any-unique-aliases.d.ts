import {
  Monster as MyGame_Example2_Monster,
  MonsterT as MyGame_Example2_MonsterT,
} from "../example2/monster.js";
import { Monster, MonsterT } from "./monster.js";
import {
  TestSimpleTableWithEnum,
  TestSimpleTableWithEnumT,
} from "./test-simple-table-with-enum.js";
export declare enum AnyUniqueAliases {
  NONE = 0,
  M = 1,
  TS = 2,
  M2 = 3,
}
export declare function unionToAnyUniqueAliases(
  type: AnyUniqueAliases,
  accessor: (
    obj: Monster | MyGame_Example2_Monster | TestSimpleTableWithEnum,
  ) => Monster | MyGame_Example2_Monster | TestSimpleTableWithEnum | null,
): Monster | MyGame_Example2_Monster | TestSimpleTableWithEnum | null;
export declare function unionListToAnyUniqueAliases(
  type: AnyUniqueAliases,
  accessor: (
    index: number,
    obj: Monster | MyGame_Example2_Monster | TestSimpleTableWithEnum,
  ) => Monster | MyGame_Example2_Monster | TestSimpleTableWithEnum | null,
  index: number,
): Monster | MyGame_Example2_Monster | TestSimpleTableWithEnum | null;
export type AnyUniqueAliasesT =
  | {
      type: "NONE";
      value: null;
    }
  | {
      type: "M";
      value: MonsterT;
    }
  | {
      type: "TS";
      value: TestSimpleTableWithEnumT;
    }
  | {
      type: "M2";
      value: MyGame_Example2_MonsterT;
    };
