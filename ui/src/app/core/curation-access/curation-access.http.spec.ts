import { provideHttpClient } from '@angular/common/http';
import { HttpTestingController, provideHttpClientTesting } from '@angular/common/http/testing';
import { TestBed } from '@angular/core/testing';
import { firstValueFrom } from 'rxjs';
import { HONUWARE_API_BASE } from '@honuware/ui/access';
import { CurationHttpAccess, normalizeReferences } from './curation-access.http';

function setUp() {
  TestBed.configureTestingModule({
    providers: [
      provideHttpClient(),
      provideHttpClientTesting(),
      { provide: HONUWARE_API_BASE, useValue: '/api' },
      CurationHttpAccess,
    ],
  });
  return {
    access: TestBed.inject(CurationHttpAccess),
    http: TestBed.inject(HttpTestingController),
  };
}

describe('CurationHttpAccess', () => {
  it("GETs the record's references, signed in", async () => {
    const { access, http } = setUp();
    const reply = firstValueFrom(access.recordReferences('venues', '7'));
    const request = http.expectOne('/api/curation/record_references/venues/7');
    expect(request.request.method).toBe('GET');
    expect(request.request.withCredentials).toBe(true);
    request.flush({ references: [{ table: 'events', column: 'venue_id', count: 3 }] });
    expect(await reply).toEqual([{ table: 'events', column: 'venue_id', count: 3 }]);
    http.verify();
  });

  it('passes a refusal on to the caller', async () => {
    const { access, http } = setUp();
    const reply = firstValueFrom(access.recordReferences('series', '2'));
    http
      .expectOne('/api/curation/record_references/series/2')
      .flush({ detail: 'Not authorized' }, { status: 403, statusText: 'Forbidden' });
    await expect(reply).rejects.toMatchObject({ status: 403 });
    http.verify();
  });
});

describe('normalizeReferences', () => {
  it('keeps the well-formed entries, with a number for each count', () => {
    expect(
      normalizeReferences([
        { table: 'events', column: 'venue_id', count: '2' },
        { table: 'series', column: 'venue_id', count: 'lots' },
        { table: 'venue_profiles' },
        null,
      ]),
    ).toEqual([
      { table: 'events', column: 'venue_id', count: 2 },
      { table: 'series', column: 'venue_id', count: 0 },
    ]);
    expect(normalizeReferences(undefined)).toEqual([]);
  });
});
