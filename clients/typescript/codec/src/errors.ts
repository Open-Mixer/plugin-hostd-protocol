// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com>
/** The codec's one error class, in a module of its own so that a node-free module (identity.ts) can throw it. */

/** A line the table does not declare, an argument no form takes, a reply that is no reply. */
export class ProtocolError extends Error {
  override name = 'ProtocolError';
}
