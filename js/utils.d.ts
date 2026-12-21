export declare const int32: Int32Array<ArrayBuffer>;
export declare const float32: Float32Array<ArrayBuffer>;
export declare const float64: Float64Array<ArrayBuffer>;
export declare const isLittleEndian: boolean;
/**
 * Types a scalar read from a buffer as a value of the enum `_type`. This is the
 * single place where a wire integer becomes an enum value; generated accessors
 * call it instead of asserting. The value is returned unchanged, so values a
 * newer schema added (and bit_flags combinations) pass through as before.
 */
export declare function toEnum<E extends number>(_type: Readonly<Record<string, E | string>>, value: number): E;
