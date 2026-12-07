import { TestBed } from '@angular/core/testing';
import { firstValueFrom } from 'rxjs';
import { provideHonuwareAccessMock } from '@honuware/ui/testing';
import { ADMIN_MOCK_SCHEMA, HONUWARE_MOCK_OPTIONS } from '../mock/honuware-mock';
import { CurationMockAccess } from './curation-access.mock';

function setUp() {
  TestBed.configureTestingModule({
    providers: [provideHonuwareAccessMock(HONUWARE_MOCK_OPTIONS), CurationMockAccess],
  });
  return TestBed.inject(CurationMockAccess);
}

describe('CurationMockAccess', () => {
  it("lists every mock foreign key that points at the table, as the server's schema would", async () => {
    const access = setUp();
    const references = await firstValueFrom(access.recordReferences('venues', '1'));
    const expected = ADMIN_MOCK_SCHEMA.tables.flatMap((table) =>
      table.foreign_keys
        .filter((key) => key.parent_table_name === 'venues')
        .map((key) => `${table.table_name}.${key.column_name}`),
    );
    expect(expected.length).toBeGreaterThan(0);
    expect(references.map((reference) => `${reference.table}.${reference.column}`)).toEqual(
      expected,
    );
  });

  it('counts the rows that point at the record, and only those', async () => {
    const access = setUp();
    const rows = HONUWARE_MOCK_OPTIONS.crud?.seedRows?.['events'] ?? [];
    const venueId = String(rows.find((row) => row['venue_id'])?.['venue_id'] ?? '');
    expect(venueId).not.toBe('');
    const events = (await firstValueFrom(access.recordReferences('venues', venueId))).find(
      (reference) => reference.table === 'events' && reference.column === 'venue_id',
    );
    expect(events?.count).toBe(rows.filter((row) => String(row['venue_id']) === venueId).length);
    const none = (await firstValueFrom(access.recordReferences('venues', '999999'))).filter(
      (reference) => reference.count > 0,
    );
    expect(none).toEqual([]);
  });

  it('gives nothing for a table no key points at', async () => {
    const access = setUp();
    expect(await firstValueFrom(access.recordReferences('no_such_table', '1'))).toEqual([]);
  });
});
