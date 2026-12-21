"use strict";
Object.defineProperty(exports, "__esModule", { value: true });
exports.isLittleEndian = exports.float64 = exports.float32 = exports.int32 = void 0;
exports.toEnum = toEnum;
exports.int32 = new Int32Array(2);
exports.float32 = new Float32Array(exports.int32.buffer);
exports.float64 = new Float64Array(exports.int32.buffer);
exports.isLittleEndian = new Uint16Array(new Uint8Array([1, 0]).buffer)[0] === 1;
/**
 * Types a scalar read from a buffer as a value of the enum `_type`. This is the
 * single place where a wire integer becomes an enum value; generated accessors
 * call it instead of asserting. The value is returned unchanged, so values a
 * newer schema added (and bit_flags combinations) pass through as before.
 */
function toEnum(_type, value) {
    return value;
}
