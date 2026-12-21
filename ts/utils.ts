export const int32 = new Int32Array(2);
export const float32 = new Float32Array(int32.buffer);
export const float64 = new Float64Array(int32.buffer);
export const isLittleEndian =
  new Uint16Array(new Uint8Array([1, 0]).buffer)[0] === 1;

/**
 * Types a scalar read from a buffer as a value of the enum `_type`. This is the
 * single place where a wire integer becomes an enum value; generated accessors
 * call it instead of asserting. The value is returned unchanged, so values a
 * newer schema added (and bit_flags combinations) pass through as before.
 */
export function toEnum<E extends number>(
  _type: Readonly<Record<string, E | string>>,
  value: number,
): E {
  return value as E;
}
