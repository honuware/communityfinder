import { InjectionToken } from '@angular/core';
import { Observable } from 'rxjs';

// AD1: the curator editors' own server calls, beside the generic CRUD they read
// and write through.

// How many rows of one referencing column point at a record.
export interface RecordReference {
  table: string;
  column: string;
  count: number;
}

export interface CurationAccess {
  // GET /api/curation/record_references/<table>/<id>: one entry for every
  // foreign key that points at the table. Every foreign key cascades, so the
  // editors read this before a delete. The server counts, because a curator
  // can't read every table that points at their records (an events curator
  // can't read the guide's venue profiles; a guide curator can't read events).
  recordReferences(table: string, id: string): Observable<RecordReference[]>;
}

export const CURATION_ACCESS = new InjectionToken<CurationAccess>('CURATION_ACCESS');
