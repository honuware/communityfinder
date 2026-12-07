import { Component } from '@angular/core';
import { TestBed } from '@angular/core/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { provideRouter, Router } from '@angular/router';
import { RouterTestingHarness } from '@angular/router/testing';
import { firstValueFrom, of, throwError } from 'rxjs';
import { vi } from 'vitest';
import { CrudAccess } from '@honuware/ui/access';
import { AuthService } from '@honuware/ui/auth';
import { ToastService } from '@honuware/ui/foundation';
import { provideHonuwareAccessMock } from '@honuware/ui/testing';
import { provideCurationAccess } from '../../../core/curation-access/curation-access.providers';
import { provideEventsAdminAccess } from '../../../core/events-admin-access/events-admin-access.providers';
import { HONUWARE_MOCK_OPTIONS } from '../../../core/mock/honuware-mock';
import { dataResultsToRecords } from '../../../core/types/events.types';
import { pacificWallClockToUs } from '../../../core/utils/events-date.utils';
import { EventGalleryEditor } from '../event-gallery-editor';
import { CurationEditPage, laterExtras, saveProblem, takenProblem } from './curation-edit';
import { curationKind, DATE_SUFFIX, TIME_SUFFIX } from './curation-kinds';
import { CurationLinksEditor } from './curation-links-editor';

@Component({ template: '' })
class Blank {}

const NOW_US = pacificWallClockToUs(2026, 8, 12, 15);

const ADMIN = {
  isAuth: true,
  personId: 1,
  isAdmin: true,
  permissions: ['admin_portal', 'manage_events', 'manage_guide'],
};
const EVENTS_CURATOR = {
  isAuth: true,
  personId: 4,
  isAdmin: false,
  permissions: ['manage_events'],
};
const GUIDE_CURATOR = { isAuth: true, personId: 5, isAdmin: false, permissions: ['manage_guide'] };

const BEAR_HAPPY_HOUR = '11';
const COMMUNITY = 12;
const BEAR = 1;
const LEATHER = 2;

async function open(url: string, authData: object = ADMIN) {
  let crud!: CrudAccess;
  const toast = { success: vi.fn(), error: vi.fn() };
  TestBed.configureTestingModule({
    providers: [
      provideRouter([
        { path: 'admin/edit/:kind', component: Blank },
        { path: 'admin/edit/:kind/new', component: CurationEditPage },
        { path: 'admin/edit/:kind/:id', component: CurationEditPage },
      ]),
      provideNoopAnimations(),
      provideHonuwareAccessMock(HONUWARE_MOCK_OPTIONS, (mocks) => (crud = mocks.crud)),
      provideEventsAdminAccess(true),
      provideCurationAccess(true),
      { provide: AuthService, useValue: { authData, authData$: of(authData) } },
      { provide: ToastService, useValue: toast },
    ],
  });
  const harness = await RouterTestingHarness.create();
  const page = await harness.navigateByUrl(url, CurationEditPage);
  await settle(harness);
  const element = () => harness.routeNativeElement as HTMLElement;
  return {
    crud,
    toast,
    harness,
    page,
    element,
    url: () => TestBed.inject(Router).url,
    set: async (column: string, value: string | boolean) => {
      page.form().controls[column].setValue(value);
      await settle(harness);
    },
    // The field under a label (Material adds a * to a required one's).
    inputFor: (label: string) =>
      Array.from(element().querySelectorAll('mat-form-field'))
        .find((field) => text(field.querySelector('mat-label')).replace(/\s*\*$/, '') === label)!
        .querySelector<HTMLInputElement>('input, textarea')!,
    button: (label: string) =>
      Array.from(element().querySelectorAll<HTMLButtonElement>('button')).find(
        (button) => text(button) === label,
      )!,
    click: async (target: HTMLElement) => {
      target.click();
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

async function rowOf(crud: CrudAccess, table: string, id: string) {
  return dataResultsToRecords(await firstValueFrom(crud.getRow(table, 'id', id)))[0];
}

async function rowsOf(crud: CrudAccess, table: string) {
  return dataResultsToRecords(await firstValueFrom(crud.getTableRows(table)));
}

// A record added straight to the store, for a test that needs one of its own.
async function added(crud: CrudAccess, table: string, value: Record<string, string>) {
  return firstValueFrom(crud.addItemFetchPrimaryKey({ table_name: table, value }));
}

function keydown(target: Element, key: string): void {
  target.dispatchEvent(new KeyboardEvent('keydown', { key, bubbles: true }));
}

async function tagIds(
  crud: CrudAccess,
  table: string,
  owner: string,
  ownerId: string,
  tag: string,
) {
  return (await rowsOf(crud, table))
    .filter((row) => row[owner] === ownerId)
    .map((row) => Number(row[tag]))
    .sort((a, b) => a - b);
}

describe('CurationEditPage (AD1)', () => {
  beforeEach(() => {
    vi.useFakeTimers({ toFake: ['Date'] });
    vi.setSystemTime(new Date(NOW_US / 1000));
  });
  afterEach(() => {
    vi.useRealTimers();
    vi.restoreAllMocks();
  });

  it("adds a venue with its columns' defaults, then opens it for a photo", async () => {
    const view = await open('/admin/edit/venues/new', EVENTS_CURATOR);
    expect(text(view.element().querySelector('h1'))).toBe('New venue');
    // No ids or stamps on the form; the neighborhood is picked by name.
    const labels = Array.from(view.element().querySelectorAll('mat-label')).map(text);
    expect(labels).toContain('Neighborhood');
    expect(labels.some((label) => /\bid\b|_us\b/i.test(label))).toBe(false);

    await view.click(view.button('Add venue'));
    expect(text(view.element().querySelector('[role="alert"]'))).toBe('Fill in Name.');

    await view.set('name', 'The Cuff');
    await view.set('neighborhood_id', '1');
    const insert = vi.spyOn(view.crud, 'addItemFetchPrimaryKey');
    await view.click(view.button('Add venue'));
    // Blank number columns stay out of the insert, so the database's defaults apply.
    const sent = insert.mock.calls[0][0].value as Record<string, string>;
    expect(sent).toMatchObject({ name: 'The Cuff', neighborhood_id: '1' });
    expect(sent).not.toHaveProperty('latitude');
    expect(sent).not.toHaveProperty('last_verified_at_us');

    const added = (await rowsOf(view.crud, 'venues')).find((row) => row['name'] === 'The Cuff')!;
    expect(added).toMatchObject({
      neighborhood_id: '1',
      status: 'open',
      volatility_tier: 'monthly',
    });
    expect(view.toast.success).toHaveBeenCalledWith('Venue added.');
    expect(view.url()).toBe(`/admin/edit/venues/${added['id']}`);
  });

  it("follows a new series' title with its slug until the slug is typed in", async () => {
    const view = await open('/admin/edit/series/new');
    await view.set('title', 'Leather & Lace Night');
    expect(view.page.form().controls['slug'].value).toBe('leather-lace-night');

    const slug = view.inputFor('Slug');
    expect(slug.value).toBe('leather-lace-night');
    slug.value = 'lace-night';
    slug.dispatchEvent(new Event('input', { bubbles: true }));
    await settle(view.harness);
    await view.set('title', 'Leather and Lace Night');
    expect(view.page.form().controls['slug'].value).toBe('lace-night');
  });

  it('fills a blank slug from the name on save', async () => {
    const view = await open('/admin/edit/categories/new');
    await view.set('display_name', 'Book Clubs');
    await view.set('slug', '');
    await view.click(view.button('Add category'));
    const added = (await rowsOf(view.crud, 'categories')).find(
      (row) => row['display_name'] === 'Book Clubs',
    )!;
    expect(added['slug']).toBe('book-clubs');
  });

  it("saves only a series' changes, stamped, with its categories and scenes", async () => {
    const view = await open(`/admin/edit/series/${BEAR_HAPPY_HOUR}`);
    expect(text(view.element().querySelector('h1'))).toBe('Bear Happy Hour');
    const checkbox = (label: string) =>
      Array.from(view.element().querySelectorAll('mat-checkbox'))
        .find((box) => text(box) === label)!
        .querySelector<HTMLInputElement>('input')!;
    expect(checkbox('Bar & club nights').checked).toBe(true);
    expect(checkbox('Bears').checked).toBe(true);

    await view.set('cadence_text', 'Thursdays, 6–10 PM');
    await view.click(checkbox('Community & social'));
    await view.click(checkbox('Bar & club nights'));
    await view.click(checkbox('Leather & kink'));
    await view.click(view.button('Save changes'));

    const row = await rowOf(view.crud, 'series', BEAR_HAPPY_HOUR);
    expect(row).toMatchObject({
      title: 'Bear Happy Hour',
      cadence_text: 'Thursdays, 6–10 PM',
      updated_us: String(NOW_US),
    });
    expect(
      await tagIds(
        view.crud,
        'series_category_assignments',
        'series_id',
        BEAR_HAPPY_HOUR,
        'category_id',
      ),
    ).toEqual([COMMUNITY]);
    expect(
      await tagIds(
        view.crud,
        'series_scene_tag_assignments',
        'series_id',
        BEAR_HAPPY_HOUR,
        'scene_tag_id',
      ),
    ).toEqual([BEAR, LEATHER]);
    expect(view.toast.success).toHaveBeenCalledWith('Series saved.');
  });

  it('writes nothing when nothing changed', async () => {
    const view = await open('/admin/edit/venues/1');
    const before = await rowOf(view.crud, 'venues', '1');
    const update = vi.spyOn(view.crud, 'updateItem');
    await view.click(view.button('Save changes'));
    expect(update).not.toHaveBeenCalled();
    expect(await rowOf(view.crud, 'venues', '1')).toEqual(before);
  });

  it('stamps the verified date only when "Mark verified now" is checked', async () => {
    const view = await open('/admin/edit/venues/1');
    expect(text(view.element().querySelector('.curation-edit__verified'))).toContain(
      "Its facts haven't been verified yet.",
    );
    view.page.markVerified.setValue(true);
    await view.click(view.button('Save changes'));
    const row = await rowOf(view.crud, 'venues', '1');
    expect(row['last_verified_at_us']).toBe(String(NOW_US));
    expect(text(view.element().querySelector('.curation-edit__verified'))).toContain(
      'Facts last verified Wed, Aug 12.',
    );
    expect(view.page.markVerified.value).toBe(false);
  });

  it("gives a series its photo and gallery, and a scene's links only under Scene links", async () => {
    const series = await open(`/admin/edit/series/${BEAR_HAPPY_HOUR}`, EVENTS_CURATOR);
    expect(series.element().querySelector('hw-photo-upload')).not.toBeNull();
    const gallery = series.harness.fixture.debugElement.query(
      (node) => node.componentInstance instanceof EventGalleryEditor,
    );
    expect((gallery.componentInstance as EventGalleryEditor).owner()).toEqual({
      column: 'series_id',
      id: 11,
      noun: 'series',
    });
    TestBed.resetTestingModule();

    // A scene's own page has no links, for anyone: they're under Guide, Scene links.
    const asAdmin = await open('/admin/edit/scene-tags/9', ADMIN);
    expect(text(asAdmin.element().querySelector('h1'))).toBe('Sapphic');
    expect(asAdmin.element().querySelector('app-curation-links-editor')).toBeNull();
    TestBed.resetTestingModule();

    const asGuide = await open('/admin/edit/scene-links/9', GUIDE_CURATOR);
    const links = asGuide.harness.fixture.debugElement.query(
      (node) => node.componentInstance instanceof CurationLinksEditor,
    );
    expect(links).not.toBeNull();
    expect(text(asGuide.element().querySelector('app-curation-links-editor'))).toContain(
      'Sapphic Seattle calendar',
    );
  });

  // Every foreign key cascades: deleting a series would delete its events.
  it("won't delete a series its events still use, and says what to do instead", async () => {
    const view = await open(`/admin/edit/series/${BEAR_HAPPY_HOUR}`);
    const events = (await rowsOf(view.crud, 'events')).filter(
      (row) => row['series_id'] === BEAR_HAPPY_HOUR,
    ).length;
    expect(events).toBeGreaterThan(1);
    const remove = vi.spyOn(view.crud, 'deleteItem');
    await view.click(view.button('Delete series'));
    await settle(view.harness);
    const confirm = view.element().querySelector('[role="alertdialog"]')!;
    expect(confirm.getAttribute('aria-labelledby')).toBe('curation-delete-title');
    expect(text(confirm)).toContain('Delete Bear Happy Hour?');
    expect(text(confirm)).toContain(`It can't be deleted while ${events} events`);
    expect(text(confirm)).toContain('When it has stopped, set its status to Closed instead.');
    expect(view.button('Delete it')).toBeUndefined();
    // The confirm holds the focus on its safe choice; Escape closes it and
    // hands the focus back to Delete.
    expect(document.activeElement).toBe(view.button('Close'));
    keydown(view.button('Close'), 'Escape');
    await settle(view.harness);
    expect(view.element().querySelector('[role="alertdialog"]')).toBeNull();
    expect(document.activeElement).toBe(view.button('Delete series'));
    expect(remove).not.toHaveBeenCalled();
  });

  it('deletes a record nothing uses, after asking on the page', async () => {
    // A category of its own: the store outlives a navigation.
    const view = await open('/admin/edit/categories/new');
    const zines = await added(view.crud, 'categories', {
      slug: 'zines',
      display_name: 'Zines',
      sort_order: '0',
      enabled: 'true',
    });
    await view.harness.navigateByUrl(`/admin/edit/categories/${zines}`);
    await settle(view.harness);
    await view.click(view.button('Delete category'));
    await settle(view.harness);
    const confirm = view.element().querySelector('[role="alertdialog"]');
    expect(text(confirm)).toContain("Delete Zines? Nothing uses it. This can't be undone.");
    expect(document.activeElement).toBe(view.button('Keep it'));

    await view.click(view.button('Keep it'));
    expect(view.element().querySelector('[role="alertdialog"]')).toBeNull();
    expect(await rowOf(view.crud, 'categories', zines)).toBeDefined();

    await view.click(view.button('Delete category'));
    await settle(view.harness);
    await view.click(view.button('Delete it'));
    expect(await rowOf(view.crud, 'categories', zines)).toBeUndefined();
    expect(view.toast.success).toHaveBeenCalledWith('Category deleted.');
    expect(view.url()).toBe('/admin/edit/categories');
  });

  it("says why a delete failed, in the server's words", async () => {
    const view = await open('/admin/edit/categories/new');
    const zines = await added(view.crud, 'categories', {
      slug: 'zines',
      display_name: 'Zines',
      sort_order: '0',
      enabled: 'true',
    });
    await view.harness.navigateByUrl(`/admin/edit/categories/${zines}`);
    await settle(view.harness);
    vi.spyOn(view.crud, 'deleteItem').mockReturnValue(
      throwError(() => ({ error: { detail: 'The database is read-only.' } })),
    );
    await view.click(view.button('Delete category'));
    await settle(view.harness);
    await view.click(view.button('Delete it'));
    expect(text(view.element().querySelector('[role="alert"]'))).toBe(
      "The category couldn't be deleted: The database is read-only.",
    );
  });

  it('refuses a slug, or a venue, another record already has', async () => {
    const view = await open('/admin/edit/categories/new');
    const [first] = await rowsOf(view.crud, 'categories');
    const insert = vi.spyOn(view.crud, 'addItemFetchPrimaryKey');
    await view.set('display_name', 'Another');
    await view.set('slug', first['slug']);
    await view.click(view.button('Add category'));
    expect(text(view.element().querySelector('[role="alert"]'))).toBe(
      'Another category already has that slug. Pick another.',
    );
    expect(insert).not.toHaveBeenCalled();
    TestBed.resetTestingModule();

    const profiles = await open('/admin/edit/venue-profiles/new', GUIDE_CURATOR);
    const [profile] = await rowsOf(profiles.crud, 'venue_profiles');
    const profileInsert = vi.spyOn(profiles.crud, 'addItemFetchPrimaryKey');
    await profiles.set('venue_id', profile['venue_id']);
    await profiles.set('slug', 'a-brand-new-slug');
    await profiles.click(profiles.button('Add venue profile'));
    expect(text(profiles.element().querySelector('[role="alert"]'))).toBe(
      'That venue already has a profile.',
    );
    expect(profileInsert).not.toHaveBeenCalled();
  });

  it("keeps a record's own slug on an edit", async () => {
    const view = await open('/admin/edit/venues/1');
    await view.set('name', 'Renamed');
    await view.click(view.button('Save changes'));
    expect(view.element().querySelector('[role="alert"]')).toBeNull();
    expect((await rowOf(view.crud, 'venues', '1'))['name']).toBe('Renamed');
  });

  it("follows a new page's section with its cadence, until the cadence is picked", async () => {
    const view = await open('/admin/edit/guide-pages/new', GUIDE_CURATOR);
    const cadence = () => view.page.form().controls['volatility_tier'];
    await view.set('section', 'adult');
    expect(cadence().value).toBe('monthly');
    await view.set('section', 'health');
    expect(cadence().value).toBe('semiannual');
    await view.set('section', 'scenes');
    expect(cadence().value).toBe('annual');
    // Picked by hand: it stays.
    cadence().setValue('quarterly');
    cadence().markAsDirty();
    await view.set('section', 'adult');
    expect(cadence().value).toBe('quarterly');
  });

  it('stops at a page in the Adult section not marked 18+', async () => {
    const view = await open('/admin/edit/guide-pages/new', GUIDE_CURATOR);
    const insert = vi.spyOn(view.crud, 'addItemFetchPrimaryKey');
    await view.set('title', 'After dark');
    await view.set('section', 'adult');
    await view.set('adult', false);
    await view.click(view.button('Add guide page'));
    expect(text(view.element().querySelector('[role="alert"]'))).toBe(
      'A page in the Adult section must be marked 18+.',
    );
    expect(insert).not.toHaveBeenCalled();
  });

  it("still opens a new series when its scenes didn't all save, and says so", async () => {
    const view = await open('/admin/edit/series/new');
    await view.set('title', 'Lace Night');
    view.page.toggleTag(curationKind('series')!.tags![0], COMMUNITY, true);
    vi.spyOn(view.crud, 'addItem').mockReturnValue(throwError(() => new Error('offline')));
    await view.click(view.button('Add series'));
    const series = (await rowsOf(view.crud, 'series')).find((row) => row['title'] === 'Lace Night')!;
    expect(view.url()).toBe(`/admin/edit/series/${series['id']}`);
    expect(view.toast.error).toHaveBeenCalledWith(
      "Series added, but some of its categories and scenes didn't save. They show as they are now: check them and save again.",
    );
  });

  it("reloads an edit's scenes when one didn't save, and says so", async () => {
    const view = await open(`/admin/edit/series/${BEAR_HAPPY_HOUR}`);
    vi.spyOn(view.crud, 'addItem').mockReturnValue(throwError(() => new Error('offline')));
    view.page.toggleTag(curationKind('series')!.tags![0], COMMUNITY, true);
    await view.click(view.button('Save changes'));
    await settle(view.harness);
    expect(text(view.element().querySelector('[role="alert"]'))).toContain(
      "Series saved, but some of its categories and scenes didn't save.",
    );
    // As the store has them: Community wasn't added.
    expect(view.page.isTagSelected(curationKind('series')!.tags![0], COMMUNITY)).toBe(false);
  });

  it('keeps Back and Cancel from leaving mid-save', async () => {
    const view = await open('/admin/edit/venues/1');
    view.page.saving.set(true);
    await settle(view.harness);
    const links = Array.from(view.element().querySelectorAll<HTMLAnchorElement>('a[mat-button]'));
    const back = links.find((link) => text(link).includes('Venues'))!;
    const cancel = links.find((link) => text(link) === 'Cancel')!;
    expect(back.getAttribute('href')).toBeNull();
    expect(cancel.getAttribute('href')).toBeNull();
    view.page.saving.set(false);
    await settle(view.harness);
    expect(cancel.getAttribute('href')).toBe('/admin/edit/venues');
  });

  it("shows a scene's links to a guide curator, with nothing else to change", async () => {
    const view = await open('/admin/edit/scene-links/9', GUIDE_CURATOR);
    expect(text(view.element().querySelector('h1'))).toBe('Sapphic');
    expect(text(view.element())).toContain('Its name and description are edited under Lists');
    expect(view.button('Save changes')).toBeUndefined();
    expect(view.button('Delete scene')).toBeUndefined();
    // Its own form has nothing to edit (the links editor has its own).
    expect(view.element().querySelectorAll('.curation-edit__form mat-form-field').length).toBe(0);
    expect(text(view.element().querySelector('app-curation-links-editor'))).toContain(
      'Sapphic Seattle calendar',
    );
    TestBed.resetTestingModule();

    const adding = await open('/admin/edit/scene-links/new', GUIDE_CURATOR);
    expect(text(adding.element().querySelector('.curation-edit__error'))).toBe(
      'A scene is added under Lists, by an events curator.',
    );
  });

  it('types a web address as one, and gives numbers no number pad without a minus sign', async () => {
    const view = await open('/admin/edit/venues/1');
    expect(view.inputFor('Website').type).toBe('url');
    expect(view.inputFor('Longitude').getAttribute('inputmode')).toBeNull();
  });

  it('saves nothing for an instant the form shows unchanged', async () => {
    const view = await open('/admin/edit/guide-pages/new', GUIDE_CURATOR);
    const [page] = await rowsOf(view.crud, 'guide_pages');
    const minute = pacificWallClockToUs(2026, 12, 18, 21, 30);
    await firstValueFrom(
      view.crud.updateItem({
        table_name: 'guide_pages',
        column_name: 'id',
        column_value: page['id'],
        value: { publish_at_us: String(minute + 42_000_000) },
      }),
    );
    await view.harness.navigateByUrl(`/admin/edit/guide-pages/${page['id']}`);
    await settle(view.harness);
    const update = vi.spyOn(view.crud, 'updateItem');
    await view.click(view.button('Save changes'));
    expect(update).not.toHaveBeenCalled();
  });

  it("offers a stored reference whose row wasn't read", async () => {
    const view = await open('/admin/edit/venues/1');
    await firstValueFrom(
      view.crud.updateItem({
        table_name: 'venues',
        column_name: 'id',
        column_value: '1',
        value: { neighborhood_id: '999' },
      }),
    );
    await view.harness.navigateByUrl('/admin/edit/venues/2');
    await view.harness.navigateByUrl('/admin/edit/venues/1');
    await settle(view.harness);
    const field = curationKind('venues')!.fields.find((f) => f.column === 'neighborhood_id')!;
    expect(view.page.refChoices(field).at(-1)).toEqual({ value: '999', label: '#999' });
  });

  it('offers a stored value its list lacks, so an old row still saves', async () => {
    const view = await open('/admin/edit/venue-profiles/201', GUIDE_CURATOR);
    // The profile is the Lantern Room's, named by its venue.
    expect(text(view.element().querySelector('h1'))).toBe('The Lantern Room');
    await firstValueFrom(
      view.crud.updateItem({
        table_name: 'venue_profiles',
        column_name: 'id',
        column_value: '201',
        value: { price_band: '$$$$' },
      }),
    );
    // Away and back: the same page reloads the row.
    await view.harness.navigateByUrl('/admin/edit/venue-profiles/202');
    await view.harness.navigateByUrl('/admin/edit/venue-profiles/201');
    await settle(view.harness);
    const field = curationKind('venue-profiles')!.fields.find((f) => f.column === 'price_band')!;
    expect(view.page.choicesFor(field).map((choice) => choice.value)).toEqual([
      '',
      '$',
      '$$',
      '$$$',
      '$$$$',
    ]);
    expect(view.page.form().controls['price_band'].value).toBe('$$$$');
  });

  it('picks when a guide page goes public, a blank time taking 10 AM', async () => {
    const view = await open('/admin/edit/guide-pages/new', GUIDE_CURATOR);
    const [date] = Array.from(
      view.element().querySelectorAll<HTMLInputElement>('hw-simple-date input'),
    );
    date.value = '12/18/2026';
    date.dispatchEvent(new Event('input', { bubbles: true }));
    await settle(view.harness);
    expect(view.page.form().controls['publish_at_us' + DATE_SUFFIX].value).toBe('2026-12-18');
    expect(view.page.form().controls['publish_at_us' + TIME_SUFFIX].value).toBe('10:00');

    await view.click(view.button('Clear goes public'));
    expect(view.page.form().controls['publish_at_us' + DATE_SUFFIX].value).toBe('');
    expect(view.page.form().controls['publish_at_us' + TIME_SUFFIX].value).toBe('');
  });

  // Found by the walkthrough: each keystroke's half-typed date ("1" is a date)
  // went back into the picker and re-set its box, so a typed date was lost.
  it('keeps a date typed key by key', async () => {
    const view = await open('/admin/edit/guide-pages/new', GUIDE_CURATOR);
    const date = () =>
      view.element().querySelectorAll<HTMLInputElement>('hw-simple-date input')[0];
    for (const key of '12/20/2026') {
      // Each key goes after what the box shows now, as typing does.
      date().value += key;
      date().dispatchEvent(new Event('input', { bubbles: true }));
      await settle(view.harness);
    }
    expect(date().value).toBe('12/20/2026');
    expect(view.page.form().controls['publish_at_us' + DATE_SUFFIX].value).toBe('2026-12-20');
    expect(view.page.form().controls['publish_at_us' + TIME_SUFFIX].value).toBe('10:00');
  });

  it("says when the record isn't there", async () => {
    const view = await open('/admin/edit/venues/999');
    expect(text(view.element().querySelector('.curation-edit__error'))).toBe(
      "That venue wasn't found. It may have been deleted.",
    );
    expect(view.element().querySelector('form')).toBeNull();
  });
});

describe('what a new record takes once added', () => {
  it('names its photo, gallery and links, the links only for a guide curator', () => {
    expect(laterExtras(curationKind('series')!, false)).toBe('a photo and a gallery');
    expect(laterExtras(curationKind('organizations')!, true)).toBe('a photo and its links');
    expect(laterExtras(curationKind('organizations')!, false)).toBe('a photo');
    // A venue profile's photo is its venue's.
    expect(laterExtras(curationKind('venue-profiles')!, true)).toBe('its links');
    expect(laterExtras(curationKind('categories')!, true)).toBe('');
  });
});

describe('takenProblem', () => {
  it('names the slug, or the venue', () => {
    const profiles = curationKind('venue-profiles')!;
    const field = (column: string) => profiles.fields.find((f) => f.column === column)!;
    expect(takenProblem(profiles, field('venue_id'))).toBe('That venue already has a profile.');
    expect(takenProblem(profiles, field('slug'))).toBe(
      'Another venue profile already has that slug. Pick another.',
    );
  });
});

describe('saveProblem', () => {
  const series = curationKind('series')!;
  const failure = (detail: string) => ({ error: { detail } });

  it('names a taken slug, or a venue that already has a profile', () => {
    expect(
      saveProblem(
        failure('duplicate key value violates unique constraint "series_slug_key"'),
        series,
      ),
    ).toBe('Another series already has that slug. Pick another.');
    expect(
      saveProblem(
        failure('duplicate key value violates unique constraint "venue_profiles_venue_id_key"'),
        curationKind('venue-profiles')!,
      ),
    ).toBe('That venue already has a profile.');
  });

  it('falls back to a plain message', () => {
    expect(saveProblem(new Error('offline'), series)).toBe(
      "The series couldn't be saved. Check the fields and try again.",
    );
    expect(
      saveProblem(failure('new row violates check constraint "series_status_check"'), series),
    ).toBe("One of the values isn't allowed here. Check the fields and try again.");
  });
});
