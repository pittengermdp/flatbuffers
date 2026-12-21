import pluginJs from "@eslint/js";
import tseslint from "typescript-eslint";

// The TypeScript runtime (ts/) and the TypeScript flatc generates (checked in
// under tests/ts) are both held to typescript-eslint's strictest type-checked
// presets. The .d.ts files under tests/ts are tsc's declaration output for the
// .ts files linted here, not generator output.
export default tseslint.config(
  { ignores: ["**/node_modules/**", "js/**", "mjs/**", "tests/ts/**/*.d.ts"] },
  {
    files: ["ts/**/*.ts", "tests/ts/**/*.ts"],
    extends: [
      pluginJs.configs.recommended,
      ...tseslint.configs.strictTypeChecked,
      ...tseslint.configs.stylisticTypeChecked,
    ],
    languageOptions: {
      parserOptions: {
        project: ["./tsconfig.json", "./tests/ts/tsconfig.strict.json"],
        tsconfigRootDir: import.meta.dirname,
      },
    },
  },
);
