// A view of a possibly shared buffer is not a BufferSource, and decode() takes both.
export function fromUTF8Array(data: BufferSource | Uint8Array): string {
  const decoder = new TextDecoder();
  return decoder.decode(data);
}

export function toUTF8Array(str: string): Uint8Array {
  const encoder = new TextEncoder();
  return encoder.encode(str);
}
