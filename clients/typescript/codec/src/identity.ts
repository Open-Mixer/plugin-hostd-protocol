// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
/**
 * A plugin's identity, the domain identity's IDENTITY_GRAMMAR (contract.d/identity): its key urn:clap:<id> and its
 * address clap:<path>[#<id>], the path percent-encoded as a pin's path is (PHD_PIN_PATH_EXCLUDED, PHD_PIN_PATH_ESCAPE).
 * Formatted and read here and nowhere else. Node-free (the package's ./identity export), so a browser bundle may
 * import it; the package's root re-exports it.
 */
import { ProtocolError } from './errors.js';

// BEGIN GENERATED IDENTITY_GRAMMAR: tools/identity-gen.py, from contract.d/identity/identity.json
/** The prefix of a CLAP plugin's key: urn:clap:<id> */
export const CLAP_KEY_PREFIX = 'urn:clap:';
/** The prefix of a CLAP plugin's address: clap:<percent-encoded path>[#<id>] */
export const CLAP_PREFIX = 'clap:';
/** Separates an address's path from its id: the last one in the address */
const ID_SEPARATOR = '#';
/** Starts a percent-encoded byte of a path: two uppercase hex digits */
const ESCAPE = '%';
// END GENERATED IDENTITY_GRAMMAR
const EXCLUDED = ',= \t\r\n';

function escaped(c: string): boolean {
  const code = c.codePointAt(0)!;
  return code < 0x20 || code === 0x7f || c === ESCAPE || c === '"' || c === '\\' || EXCLUDED.includes(c);
}

/**
 * A path as the word of a pin: every separator of pin_set's words, whitespace, the escape, a quote, a backslash and a
 * control byte as %XX (uppercase hex) of its UTF-8 bytes, the rest as it is.
 *
 * PRE: none (any string). POST: a word with no whitespace, separator, quote or backslash that decodePath reads back.
 */
export function encodePath(path: string): string {
  const utf8 = new TextEncoder();
  let out = '';
  for (const c of path) {
    out += escaped(c) ? [...utf8.encode(c)].map((b) => '%' + b.toString(16).toUpperCase().padStart(2, '0')).join('') : c;
  }
  return out;
}

/**
 * A percent-encoded path as it is; ProtocolError for a % not followed by two hex digits, as the daemon refuses.
 *
 * PRE: none (any string). POST: the bytes each %XX names, the rest as it is; a bare % throws ProtocolError.
 */
export function decodePath(encoded: string): string {
  const raw = new TextEncoder().encode(encoded);
  const out: number[] = [];
  for (let i = 0; i < raw.length; ) {
    if (raw[i] === ESCAPE.charCodeAt(0)) {
      const digits = String.fromCharCode(...raw.slice(i + 1, i + 3));
      if (!/^[0-9a-fA-F]{2}$/.test(digits)) throw new ProtocolError(`'%' not followed by two hex digits in ${encoded}`);
      out.push(parseInt(digits, 16));
      i += 3;
    } else {
      out.push(raw[i]!);
      i += 1;
    }
  }
  return new TextDecoder().decode(new Uint8Array(out));
}

/** The parts of a CLAP plugin's address: the path of its .clap file as it is, and its id, absent for a file's address. */
export interface ClapAddressParts {
  readonly path: string;
  readonly id?: string;
}

/**
 * A CLAP plugin's key: urn:clap: and its id as it is.
 *
 * PRE: `id` is a clap_plugin_descriptor.id, not empty. POST: `clapKeyId(clapKey(id)) === id`; ProtocolError for an empty id.
 */
export function clapKey(id: string): string {
  if (!id) throw new ProtocolError('a CLAP plugin key needs an id');
  return CLAP_KEY_PREFIX + id;
}

/**
 * The id a CLAP plugin's key names.
 *
 * PRE: none (any string). POST: the id after urn:clap:, or undefined for a string that is not a CLAP key (another
 * format's key, a bare id, an address, or urn:clap: with nothing after it).
 */
export function clapKeyId(key: string): string | undefined {
  return key.startsWith(CLAP_KEY_PREFIX) && key.length > CLAP_KEY_PREFIX.length ? key.slice(CLAP_KEY_PREFIX.length) : undefined;
}

/**
 * A CLAP plugin's address as the daemon takes it: clap:, its path percent-encoded (encodePath), then # and its id; with no
 * id, the address of the file.
 *
 * PRE: `path` not empty and holding no NUL; `id`, when given, not empty and holding no #. POST: one bare word that
 * `clapAddressParts` reads back to `{ path, id }`; ProtocolError for anything the PRE refuses.
 */
export function clapAddress(path: string, id?: string): string {
  if (!path || path.includes('\0')) throw new ProtocolError(`a CLAP address needs a path with no NUL: ${JSON.stringify(path)}`);
  if (id === undefined) return CLAP_PREFIX + encodePath(path);
  if (!id || id.includes(ID_SEPARATOR)) throw new ProtocolError(`a CLAP plugin id is not empty and holds no ${ID_SEPARATOR}: ${JSON.stringify(id)}`);
  return CLAP_PREFIX + encodePath(path) + ID_SEPARATOR + id;
}

/**
 * The parts of a CLAP plugin's address, its path decoded: the id is what follows the last #, so a path may hold one.
 *
 * PRE: none (any string). POST: `{ path, id }`, `id` absent for an address with no #; undefined for a string that is not
 * a CLAP address (another prefix, an empty path or id, an escape not followed by two hex digits, an escaped NUL), as
 * the daemon refuses the same words.
 */
export function clapAddressParts(address: string): ClapAddressParts | undefined {
  if (!address.startsWith(CLAP_PREFIX)) return undefined;
  const rest = address.slice(CLAP_PREFIX.length);
  const at = rest.lastIndexOf(ID_SEPARATOR);
  const encoded = at < 0 ? rest : rest.slice(0, at);
  const id = at < 0 ? undefined : rest.slice(at + 1);
  if (!encoded || id === '') return undefined;
  let path: string;
  try {
    path = decodePath(encoded);
  } catch {
    return undefined;
  }
  if (path.includes('\0')) return undefined;
  return id === undefined ? { path } : { path, id };
}

/**
 * The address a clap: word names, in either spelling it was saved in: the codec's address (the path percent-encoded)
 * as it is, or the plain spelling (the path as it is, as writers wrote it before the codec: "clap:/p/My Plugins/x.clap",
 * "clap:/x/100%.clap#id") made the address. A saved key is read through it, so a file written before loads.
 *
 * PRE: none (any string). POST: the address clapAddressParts reads back to the word's path and id; undefined for a word
 * that is no clap: word or has an empty path or id. A plain path that holds a valid %XX is read as encoded.
 */
export function clapAddressOf(word: string): string | undefined {
  const parts = clapAddressParts(word);
  if (parts !== undefined) return clapAddress(parts.path, parts.id);
  if (!word.startsWith(CLAP_PREFIX)) return undefined;
  const rest = word.slice(CLAP_PREFIX.length);
  const at = rest.lastIndexOf(ID_SEPARATOR);
  const path = at < 0 ? rest : rest.slice(0, at);
  const id = at < 0 ? undefined : rest.slice(at + 1);
  if (!path || id === '' || path.includes('\0')) return undefined;
  return clapAddress(path, id);
}

/**
 * A plugin uri as the daemon takes it: a clap: uri written with its path as it is (unencoded) made its address
 * (clapAddress), so any file name is one bare word; any other uri as it is.
 *
 * PRE: none (any string). POST: the address of a clap: uri with a path and an id, else `uri` unchanged; ProtocolError
 * for a path holding a NUL.
 */
export function uriWord(uri: string): string {
  if (!uri.startsWith(CLAP_PREFIX)) return uri;
  const rest = uri.slice(CLAP_PREFIX.length);
  const at = rest.lastIndexOf(ID_SEPARATOR);
  if (at <= 0 || at === rest.length - 1) return uri;
  return clapAddress(rest.slice(0, at), rest.slice(at + 1));
}

/**
 * What a pin is keyed by: a clap: uri with its path decoded, so every spelling of one uri is one key.
 *
 * PRE: none (any string). POST: clap:<decoded path>#<id> for an address with an id clapAddressParts reads, else `uri`.
 */
export function pinKey(uri: string): string {
  const parts = uri.includes(ID_SEPARATOR) ? clapAddressParts(uri) : undefined;
  return parts ? `${CLAP_PREFIX}${parts.path}${ID_SEPARATOR}${parts.id}` : uri;
}

