import { firstValueFrom, Observable, of, throwError } from 'rxjs';
import { CrudAccess } from '@honuware/ui/access';
import {
  CurationAccess,
  RecordReference,
} from '../../../core/curation-access/curation-access';
import { CurationDependent } from './curation-kinds';
import {
  countDependents,
  DependentCount,
  deleteBlocker,
  listed,
  refOptions,
  takenByAnother,
} from './curation-data';

const EVENTS: CurationDependent = { table: 'events', column: 'venue_id', one: 'event', many: 'events' };
const SERIES: CurationDependent = {
  table: 'series',
  column: 'venue_id',
  one: 'series',
  many: 'series',
};
const PROFILES: CurationDependent = {
  table: 'venue_profiles',
  column: 'venue_id',
  one: 'guide profile',
  many: 'guide profiles',
};

// A CRUD access whose filtered read answers per table: rows (with ids), or an
// HTTP-like failure.
function crudAnswering(
  answers: Record<string, { ids: string[] } | { status: number }>,
): CrudAccess {
  return {
    getFilteredTableRows: (table: string): Observable<unknown> => {
      const answer = answers[table];
      if (!answer || 'status' in answer) {
        return throwError(() => ({ status: answer?.status ?? 0 }));
      }
      return of({
        totalCount: answer.ids.length,
        sortedColumnNames: ['id'],
        dataTable: answer.ids.map((id) => [id]),
      });
    },
  } as unknown as CrudAccess;
}

const counted = (dependent: CurationDependent, count: number): DependentCount => ({
  dependent,
  count,
});

// A CurationAccess answering every record with these references, or failing;
// it notes what it was asked.
function curationAnswering(references: RecordReference[] | 'fails') {
  const asked: string[] = [];
  const access: CurationAccess = {
    recordReferences: (table: string, id: string) => {
      asked.push(`${table}/${id}`);
      return references === 'fails'
        ? throwError(() => ({ status: 503 }))
        : of(references);
    },
  };
  return { access, asked };
}

describe('a delete waits until nothing uses the record', () => {
  it("takes each dependent's count from the server's references", async () => {
    const { access, asked } = curationAnswering([
      { table: 'events', column: 'venue_id', count: 3 },
      { table: 'venue_profiles', column: 'venue_id', count: 1 },
      // Another column of a dependent's table isn't the dependent.
      { table: 'series', column: 'other_venue_id', count: 9 },
      { table: 'listing_reports', column: 'venue_id', count: 2 },
    ]);
    expect(
      await firstValueFrom(countDependents(access, 'venues', [EVENTS, SERIES, PROFILES], '7')),
    ).toEqual([counted(EVENTS, 3), counted(SERIES, 0), counted(PROFILES, 1)]);
    expect(asked).toEqual(['venues/7']);
  });

  it('asks nothing for a kind with no dependents, and gives null when the count fails', async () => {
    const quiet = curationAnswering([]);
    expect(await firstValueFrom(countDependents(quiet.access, 'categories', [], '7'))).toEqual([]);
    expect(quiet.asked).toEqual([]);
    const failing = curationAnswering('fails');
    expect(
      await firstValueFrom(countDependents(failing.access, 'venues', [EVENTS], '7')),
    ).toBeNull();
  });

  it('lets a record nothing uses go', () => {
    expect(deleteBlocker([counted(EVENTS, 0), counted(SERIES, 0)], 'Close it.')).toBe('');
    expect(deleteBlocker([])).toBe('');
  });

  it('names what uses it, and what to do instead', () => {
    expect(deleteBlocker([counted(EVENTS, 1)])).toBe("It can't be deleted while 1 event uses it.");
    expect(
      deleteBlocker(
        [counted(EVENTS, 3), counted(SERIES, 1), counted(PROFILES, 0)],
        'When a venue has gone, set its status to Closed instead.',
      ),
    ).toBe(
      "It can't be deleted while 3 events and 1 series use it. When a venue has gone, set its status to Closed instead.",
    );
  });

  it("holds it when what uses it couldn't be counted", () => {
    expect(deleteBlocker(null, 'Close it.')).toBe(
      "What uses it couldn't be checked, so it can't be deleted now. Please try again.",
    );
  });

  it('joins a list as a sentence does', () => {
    expect(listed([])).toBe('');
    expect(listed(['a'])).toBe('a');
    expect(listed(['a', 'b'])).toBe('a and b');
    expect(listed(['a', 'b', 'c'])).toBe('a, b and c');
  });
});

describe('takenByAnother', () => {
  it('finds another row holding the value, but not the record itself', async () => {
    const crud = crudAnswering({ categories: { ids: ['4'] } });
    expect(await firstValueFrom(takenByAnother(crud, 'categories', 'slug', 'bar', null))).toBe(
      true,
    );
    expect(await firstValueFrom(takenByAnother(crud, 'categories', 'slug', 'bar', '4'))).toBe(
      false,
    );
  });

  it('leaves a failed read to the server', async () => {
    const crud = crudAnswering({ categories: { status: 503 } });
    expect(await firstValueFrom(takenByAnother(crud, 'categories', 'slug', 'bar', null))).toBe(
      false,
    );
  });
});

describe('refOptions', () => {
  const labels = new Map([['neighborhoods', new Map([['1', 'Capitol Hill'], ['2', '']])]]);
  const ref = { table: 'neighborhoods', labelColumn: 'display_name' };

  it('offers the rows by name', () => {
    expect(refOptions(labels, ref)).toEqual([
      { value: '2', label: '#2' },
      { value: '1', label: 'Capitol Hill' },
    ]);
  });

  it("keeps a stored value whose row wasn't read", () => {
    expect(refOptions(labels, ref, '9').at(-1)).toEqual({ value: '9', label: '#9' });
    expect(refOptions(labels, ref, '1')).toHaveLength(2);
  });
});
