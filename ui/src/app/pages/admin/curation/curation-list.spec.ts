import { Component } from '@angular/core';
import { TestBed } from '@angular/core/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { provideRouter, Router } from '@angular/router';
import { RouterTestingHarness } from '@angular/router/testing';
import { of, throwError } from 'rxjs';
import { vi } from 'vitest';
import { CrudAccess, HONUWARE_CRUD_ACCESS } from '@honuware/ui/access';
import { AuthService } from '@honuware/ui/auth';
import { provideHonuwareAccessMock } from '@honuware/ui/testing';
import { HONUWARE_MOCK_OPTIONS } from '../../../core/mock/honuware-mock';
import { pacificWallClockToUs } from '../../../core/utils/events-date.utils';
import { curationKind } from './curation-kinds';
import { CurationListPage, listItems } from './curation-list';

@Component({ template: '' })
class Blank {}

const NOW_US = pacificWallClockToUs(2026, 8, 12, 15);

const EVENTS_CURATOR = {
  isAuth: true,
  personId: 4,
  isAdmin: false,
  permissions: ['manage_events'],
};
const GUIDE_CURATOR = { isAuth: true, personId: 5, isAdmin: false, permissions: ['manage_guide'] };

async function open(url: string, authData: object = EVENTS_CURATOR) {
  let crud!: CrudAccess;
  TestBed.configureTestingModule({
    providers: [
      provideRouter([
        { path: 'admin', component: Blank },
        { path: 'admin/edit/:kind', component: CurationListPage },
        { path: 'admin/edit/:kind/new', component: Blank },
        { path: 'admin/edit/:kind/:id', component: Blank },
      ]),
      provideNoopAnimations(),
      provideHonuwareAccessMock(HONUWARE_MOCK_OPTIONS, (mocks) => (crud = mocks.crud)),
      { provide: AuthService, useValue: { authData, authData$: of(authData) } },
    ],
  });
  const harness = await RouterTestingHarness.create();
  await harness.navigateByUrl(url, CurationListPage);
  await settle(harness);
  const element = () => harness.routeNativeElement as HTMLElement;
  return {
    crud,
    harness,
    element,
    names: () => Array.from(element().querySelectorAll('.curation-list__name')).map(text),
    tabs: () => Array.from(element().querySelectorAll('[mat-tab-link]')).map(text),
    search: async (value: string) => {
      const input = element().querySelector<HTMLInputElement>('input[type="search"]')!;
      input.value = value;
      input.dispatchEvent(new Event('input', { bubbles: true }));
      await settle(harness);
    },
  };
}

async function settle(harness: RouterTestingHarness): Promise<void> {
  harness.detectChanges();
  await harness.fixture.whenStable();
  harness.detectChanges();
}

function text(element: Element | null | undefined): string {
  return (element?.textContent ?? '').replace(/\s+/g, ' ').trim();
}

describe('CurationListPage (AD1)', () => {
  beforeEach(() => {
    vi.useFakeTimers({ toFake: ['Date'] });
    vi.setSystemTime(new Date(NOW_US / 1000));
  });
  afterEach(() => vi.useRealTimers());

  it('lists the venues by name, each linking to its editor, with Add', async () => {
    const view = await open('/admin/edit/venues');
    expect(text(view.element().querySelector('h1'))).toBe('Venues');
    expect(view.names()).toEqual([
      'Columbia City Social Club',
      'Driftwood Hall',
      'Eastside Commons',
      'The Lantern Room',
    ]);
    const lantern = view.element().querySelector('[data-id="1"]')!;
    expect(text(lantern)).toContain('1400 E Pine St, Seattle, WA 98122 · Capitol Hill');
    expect(lantern.querySelector('a')?.getAttribute('href')).toBe('/admin/edit/venues/1');
    const add = Array.from(view.element().querySelectorAll('a')).find(
      (link) => text(link) === 'add Add venue',
    );
    expect(add?.getAttribute('href')).toBe('/admin/edit/venues/new');
    // One kind: no tabs, and no tab panel either.
    expect(view.tabs()).toEqual([]);
    expect(view.element().querySelector('[role="tabpanel"], mat-tab-nav-panel')).toBeNull();
  });

  it("shows a status that isn't open", async () => {
    const view = await open('/admin/edit/series');
    const status = (id: string) =>
      text(view.element().querySelector(`[data-id="${id}"] .curation-list__status`));
    expect(status('11')).toBe('');
    expect(status('12')).toBe('Seasonal');
    expect(status('13')).toBe('Closed');
  });

  it('searches names and summaries, ignoring case and accents', async () => {
    const view = await open('/admin/edit/neighborhoods');
    await view.search('EASTSIDE kirk');
    expect(view.names()).toEqual(['Kirkland']);
    await view.search('nowhere');
    expect(text(view.element().querySelector('.curation-list__empty'))).toBe(
      'Nothing matches "nowhere".',
    );
  });

  it('lists categories, scenes and neighborhoods under Lists, by their sort order', async () => {
    const view = await open('/admin/edit/scene-tags');
    expect(text(view.element().querySelector('h1'))).toBe('Lists');
    expect(view.tabs()).toEqual(['Categories', 'Scenes', 'Neighborhoods']);
    expect(view.names().slice(0, 3)).toEqual(['Bears', 'Leather & kink', 'Jocks & sports']);

    await view.harness.navigateByUrl('/admin/edit/categories');
    await settle(view.harness);
    expect(view.names()[0]).toBe('Bar & club nights');
    expect(TestBed.inject(Router).url).toBe('/admin/edit/categories');
  });

  it("gives a guide curator the guide's tabs", async () => {
    const view = await open('/admin/edit/organizations', GUIDE_CURATOR);
    expect(text(view.element().querySelector('h1'))).toBe('Guide');
    expect(view.tabs()).toEqual([
      'Pages',
      'Venue profiles',
      'Organizations',
      'Places',
      'Services',
      'Scene links',
    ]);
    expect(view.names()).toContain('Harbor Voices Chorus');
    expect(view.element().querySelector('mat-tab-nav-panel')).not.toBeNull();
  });

  it("lists the scenes for their links, with nothing to add", async () => {
    const view = await open('/admin/edit/scene-links', GUIDE_CURATOR);
    expect(view.names()).toContain('Sapphic');
    expect(
      Array.from(view.element().querySelectorAll('a')).some((link) => text(link).includes('Add')),
    ).toBe(false);
    expect(view.element().querySelector('[data-id="9"] a')?.getAttribute('href')).toBe(
      '/admin/edit/scene-links/9',
    );
  });

  it("says when the list can't be read", async () => {
    const view = await open('/admin/edit/venues');
    const crud = TestBed.inject(HONUWARE_CRUD_ACCESS);
    vi.spyOn(crud, 'getRowsByColumn').mockReturnValue(throwError(() => new Error('down')));
    await view.harness.navigateByUrl('/admin/edit/event-sources');
    await settle(view.harness);
    expect(text(view.element().querySelector('.curation-list__error'))).toBe(
      "The event sources couldn't be loaded. Please try again.",
    );
  });
});

describe('listItems', () => {
  it('names a record with no name by its kind and id', () => {
    const venues = curationKind('venues')!;
    expect(listItems(venues, [{ id: '7', name: '' }], new Map())[0].title).toBe('venue #7');
  });
});
