import { TestBed } from '@angular/core/testing';
import { By } from '@angular/platform-browser';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { provideRouter } from '@angular/router';
import { RouterTestingHarness } from '@angular/router/testing';
import { HONUWARE_API_BASE } from '@honuware/ui/access';
import { AuthData, AuthService } from '@honuware/ui/auth';
import { ToastService } from '@honuware/ui/foundation';
import { BehaviorSubject } from 'rxjs';
import { vi } from 'vitest';
import { provideCommunityAccess } from '../../core/community-access/community-access.providers';
import { ClaimItem, FEEDBACK_ACCESS } from '../../core/feedback-access/feedback-access';
import { FeedbackMockAccess } from '../../core/feedback-access/feedback-access.mock';
import { CLAIM_CHECKS } from '../../core/feedback-access/feedback-labels';
import { FeedbackMockStore, StoredReport } from '../../core/mock/feedback-mock-store';
import { pacificWallClockToUs } from '../../core/utils/events-date.utils';
import { ContributionsPage } from './contributions';
import { MyListings } from './my-listings';

// Wed Aug 12, 2026, 3:00 PM Pacific: the mock dataset's reference week, when
// Bear Happy Hour (series 11) has three Thursdays coming up.
const NOW_US = pacificWallClockToUs(2026, 8, 12, 15);
const DAY_US = 86_400_000_000;

const MEMBER: AuthData = {
  isAuth: true,
  personId: 7,
  firstName: 'Pat',
  lastName: 'Member',
  email: 'pat@example.com',
  createdAt: '',
  isAdmin: false,
  roles: [],
  permissions: [],
  mustChangePassword: false,
};

function report(id: number, extra: Partial<StoredReport> = {}): StoredReport {
  return {
    id,
    kind: 'closed',
    page_path: '/guide/venues/by-id/1',
    page_title: 'The Lantern Room',
    message: 'It closed last week.',
    photo: '',
    effective_date_us: null,
    reply_email: '',
    from_member: true,
    from_owner: false,
    source: 'site',
    status: 'new',
    reviewed_us: null,
    verified_stamped: false,
    created_us: NOW_US - id * DAY_US,
    updated_us: NOW_US - id * DAY_US,
    target_type: 'venue',
    target_id: 1,
    target_name: 'The Lantern Room',
    target_path: '/guide/venues/by-id/1',
    review_notes: '',
    reviewed_by_person_id: null,
    person_id: 7,
    ...extra,
  };
}

function claim(id: number, extra: Partial<ClaimItem> = {}): ClaimItem {
  return {
    id,
    relationship: 'owner',
    how_to_verify: '',
    status: 'pending',
    review_notes: '',
    reviewed_us: null,
    created_us: NOW_US - id * DAY_US,
    updated_us: NOW_US - id * DAY_US,
    target_type: 'organization',
    target_id: 302,
    target_name: 'Harbor Voices Chorus',
    target_path: '/guide/orgs/harbor-voices-chorus',
    person_id: 7,
    claimant_name: 'Pat Member',
    claimant_email: 'pat@example.com',
    reviewed_by_person_id: null,
    ...extra,
  };
}

async function open(url: string, seed: (store: FeedbackMockStore) => void = () => undefined) {
  TestBed.configureTestingModule({
    providers: [
      provideNoopAnimations(),
      provideRouter([{ path: 'account/contributions', component: ContributionsPage }]),
      provideCommunityAccess(true),
      { provide: HONUWARE_API_BASE, useValue: '/api' },
      { provide: AuthService, useValue: { authData: MEMBER, authData$: new BehaviorSubject(MEMBER) } },
      { provide: FEEDBACK_ACCESS, useClass: FeedbackMockAccess },
      // A real toast's snack bar holds whenStable() open until it closes.
      { provide: ToastService, useValue: { success: vi.fn(), error: vi.fn() } },
    ],
  });
  const store = TestBed.inject(FeedbackMockStore);
  seed(store);
  const harness = await RouterTestingHarness.create();
  await harness.navigateByUrl(url, ContributionsPage);
  harness.detectChanges();
  await harness.fixture.whenStable();
  harness.detectChanges();
  const element = harness.routeNativeElement as HTMLElement;
  const card = (id: number) => element.querySelector<HTMLElement>(`[data-id="${id}"]`)!;
  const click = async (within: Element, label: string) => {
    button(within, label).click();
    harness.detectChanges();
    await harness.fixture.whenStable();
    harness.detectChanges();
  };
  return { harness, element, store, card, click };
}

function text(element: Element | null | undefined): string {
  return element?.textContent?.replace(/\s+/g, ' ').trim() ?? '';
}

function button(within: Element, label: string): HTMLButtonElement {
  const found = Array.from(within.querySelectorAll('button')).find((entry) => text(entry) === label);
  if (!found) throw new Error(`No "${label}" button`);
  return found;
}

function type(field: HTMLTextAreaElement | HTMLInputElement, value: string): void {
  field.value = value;
  field.dispatchEvent(new Event('input'));
}

describe('ContributionsPage', () => {
  beforeEach(() => {
    vi.useFakeTimers({ toFake: ['Date'] });
    vi.setSystemTime(new Date(NOW_US / 1000));
  });
  afterEach(() => {
    vi.useRealTimers();
    vi.restoreAllMocks();
  });

  describe('Reports & tips', () => {
    it('says what to do when there are none', async () => {
      const { element } = await open('/account/contributions');
      expect(text(element.querySelector('h1'))).toBe('Your contributions');
      const empty = element.querySelector('.contributions__empty')!;
      expect(text(empty)).toContain("You haven't sent any reports or tips while signed in.");
      expect(empty.querySelector('a')?.getAttribute('href')).toBe('/tips');
    });

    it('lists each with where it stands; only a new one can be changed', async () => {
      const { card } = await open('/account/contributions', (store) => {
        store.reports.push(
          report(1),
          report(2, { kind: 'tip', target_type: '', target_id: null, target_name: '', target_path: '' }),
          report(3, { status: 'resolved', reviewed_us: NOW_US - DAY_US }),
        );
      });
      expect(text(card(1).querySelector('h2'))).toBe('The Lantern Room');
      expect(card(1).querySelector('h2 a')?.getAttribute('href')).toBe('/guide/venues/by-id/1');
      expect(text(card(1).querySelector('.contributions__status'))).toBe('Waiting for a look');
      expect(text(card(1))).toContain("It's closed · Sent Tue, Aug 11");
      expect(Array.from(card(1).querySelectorAll('button')).map(text)).toEqual(['Edit', 'Withdraw']);

      expect(text(card(2).querySelector('h2'))).toBe('A tip');

      expect(text(card(3).querySelector('.contributions__status'))).toBe('Done');
      expect(text(card(3))).toContain('We looked at it Tue, Aug 11.');
      expect(card(3).querySelectorAll('button')).toHaveLength(0);
    });

    it('changes a report’s kind and words, keeping it in its group', async () => {
      const { card, click, store } = await open('/account/contributions', (store) => {
        store.reports.push(report(1));
      });
      await click(card(1), 'Edit');
      expect(Array.from(card(1).querySelectorAll('mat-radio-button')).map(text)).toEqual([
        "It's closed",
        'It moved',
        'Something here is wrong or out of date',
        "There's something new",
      ]);
      card(1).querySelectorAll<HTMLInputElement>('mat-radio-button input')[1].click();
      type(card(1).querySelector('textarea')!, 'Moved to Pike Street.');
      await click(card(1), 'Save');
      expect(TestBed.inject(ToastService).success).toHaveBeenCalledWith('Saved.');
      expect(store.reports[0]).toMatchObject({ kind: 'moved', message: 'Moved to Pike Street.' });
      expect(text(card(1))).toContain('It moved');
      expect(text(card(1))).toContain('Moved to Pike Street.');
    });

    // Found in the 12/5 live walkthrough: the error stayed after it was fixed.
    it('drops an edit’s error once they change it', async () => {
      const { harness, card, click } = await open('/account/contributions', (store) => {
        store.reports.push(report(1));
      });
      await click(card(1), 'Edit');
      type(card(1).querySelector('textarea')!, '  ');
      await click(card(1), 'Save');
      expect(card(1).querySelector('[data-field="message"]')).not.toBeNull();
      type(card(1).querySelector('textarea')!, 'Closed for good.');
      harness.detectChanges();
      expect(card(1).querySelector('[data-field="message"]')).toBeNull();
    });

    it('withdraws one after a confirm in the page', async () => {
      const { element, card, click, store } = await open('/account/contributions', (store) => {
        store.reports.push(report(1));
      });
      await click(card(1), 'Withdraw');
      expect(text(card(1).querySelector('[role="alertdialog"]'))).toContain(
        "Withdraw this report? We won't look at it.",
      );
      await click(card(1), 'Keep it');
      expect(store.reports).toHaveLength(1);
      await click(card(1), 'Withdraw');
      await click(card(1), 'Withdraw it');
      expect(store.reports).toHaveLength(0);
      expect(element.querySelector('[data-id="1"]')).toBeNull();
    });
  });

  describe('Listings you manage', () => {
    it('opens from ?tab=listings, and says what to do when there are none', async () => {
      const { element } = await open('/account/contributions?tab=listings');
      expect(text(element.querySelector('.contributions__empty'))).toContain("You haven't claimed a listing.");
    });

    it('changes or withdraws a pending claim', async () => {
      const { card, click, store } = await open('/account/contributions?tab=listings', (store) => {
        store.claims.push(claim(1, { how_to_verify: `- ${CLAIM_CHECKS[0]}\nCall me.` }));
      });
      expect(text(card(1).querySelector('.contributions__status'))).toBe('Waiting for a look');
      expect(text(card(1))).toContain('Organization · I own it');
      // The ticks as a list, the note under them (12/5 live walkthrough).
      expect(Array.from(card(1).querySelectorAll('.contributions__checks li')).map(text)).toEqual([CLAIM_CHECKS[0]]);
      expect(text(card(1).querySelector('.contributions__message'))).toBe('Call me.');
      await click(card(1), 'Edit');
      const boxes = card(1).querySelectorAll<HTMLInputElement>('mat-checkbox input');
      expect(Array.from(boxes).map((box) => box.checked)).toEqual([true, false, false]);
      expect(card(1).querySelector('textarea')!.value).toBe('Call me.');
      card(1).querySelectorAll<HTMLInputElement>('mat-radio-button input')[2].click();
      await click(card(1), 'Save');
      expect(store.claims[0].relationship).toBe('organizer');
      expect(store.claims[0].how_to_verify).toBe(`- ${CLAIM_CHECKS[0]}\nCall me.`);

      await click(card(1), 'Withdraw');
      await click(card(1), 'Withdraw it');
      expect(store.claims).toHaveLength(0);
    });

    it('tells a listing that isn’t public right now from one that was removed', async () => {
      const { card, click } = await open('/account/contributions?tab=listings', (store) => {
        const unnamed = { target_name: '', target_path: '' };
        store.claims.push(
          claim(1, { ...unnamed, target_type: 'series', target_withheld: true }),
          claim(2, unnamed),
        );
      });
      expect(text(card(1).querySelector('.contributions__heading'))).toBe(
        "A listing that isn't public right now",
      );
      expect(text(card(2).querySelector('.contributions__heading'))).toBe(
        'A listing that has been removed',
      );
      await click(card(1), 'Withdraw');
      expect(text(card(1).querySelector('.contributions__confirm'))).toContain(
        'Withdraw your claim on this listing?',
      );
    });

    it('sends an approved listing’s update and "Everything’s still right", marked as the owner’s', async () => {
      const { card, click, store } = await open('/account/contributions?tab=listings', (store) => {
        store.claims.push(claim(1, { status: 'approved', reviewed_us: NOW_US - DAY_US }));
      });
      expect(Array.from(card(1).querySelectorAll('button')).map(text)).toEqual([
        'Send an update',
        "Everything's still right",
        'Stop managing this',
      ]);
      await click(card(1), 'Send an update');
      await click(card(1), 'Send');
      expect(text(card(1).querySelector('[data-field="message"]'))).toBe('Tell us what changed.');
      type(card(1).querySelector('textarea')!, 'Rehearsals move to Tuesdays.');
      await click(card(1), 'Send');
      expect(store.reports[0]).toMatchObject({
        kind: 'owner_update',
        target_type: 'organization',
        target_id: 302,
        page_path: '/guide/orgs/harbor-voices-chorus',
        message: 'Rehearsals move to Tuesdays.',
        from_owner: true,
      });

      await click(card(1), "Everything's still right");
      expect(store.reports[1]).toMatchObject({ kind: 'owner_confirmed', message: '', from_owner: true });
    });

    it('lets a series’ owner pick one of its upcoming dates', async () => {
      const { card, click, harness } = await open('/account/contributions?tab=listings', (store) => {
        store.claims.push(
          claim(1, {
            status: 'approved',
            target_type: 'series',
            target_id: 11,
            target_name: 'Bear Happy Hour',
            target_path: '/events/series/bear-happy-hour',
          }),
        );
      });
      const sendReport = vi.spyOn(TestBed.inject(FEEDBACK_ACCESS), 'sendReport');
      await click(card(1), 'Send an update');
      const component = harness.fixture.debugElement.query(By.directive(MyListings))
        .componentInstance as MyListings;
      const dates = component.seriesDates();
      expect(dates.map((date) => date.label)).toEqual([
        'Thu, Aug 13, 6:00 PM',
        'Thu, Aug 20, 6:00 PM',
        'Thu, Aug 27, 6:00 PM',
      ]);
      component.updateForm.setValue({ about: dates[0].id, message: 'Cancelled this week.' });
      await click(card(1), 'Send');
      expect(sendReport).toHaveBeenCalledWith(
        expect.objectContaining({
          kind: 'owner_update',
          target_type: 'event',
          target_id: dates[0].id,
          page_path: `/events/${dates[0].id}`,
        }),
        true,
      );
    });

    it('stops managing an approved listing after a confirm', async () => {
      const { card, click, store } = await open('/account/contributions?tab=listings', (store) => {
        store.claims.push(claim(1, { status: 'approved' }));
      });
      await click(card(1), 'Stop managing this');
      expect(text(card(1).querySelector('[role="alertdialog"]'))).toContain(
        'Stop managing Harbor Voices Chorus? You can claim it again later.',
      );
      await click(card(1), 'Stop managing it');
      expect(store.claims).toHaveLength(0);
    });

    it('keeps a declined claim on record, with our note and nothing to do', async () => {
      const { card } = await open('/account/contributions?tab=listings', (store) => {
        store.claims.push(
          claim(1, { status: 'rejected', review_notes: 'We couldn’t reach the business.', reviewed_us: NOW_US }),
        );
      });
      expect(text(card(1).querySelector('.contributions__status'))).toBe('Not approved');
      expect(text(card(1).querySelector('.contributions__note'))).toBe(
        'Our note: We couldn’t reach the business.',
      );
      expect(card(1).querySelectorAll('button')).toHaveLength(0);
    });
  });
});
