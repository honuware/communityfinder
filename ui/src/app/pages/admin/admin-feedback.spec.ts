import { Type } from '@angular/core';
import { ComponentFixture, TestBed } from '@angular/core/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { provideRouter } from '@angular/router';
import { AuthData, AuthService } from '@honuware/ui/auth';
import { ToastService } from '@honuware/ui/foundation';
import { BehaviorSubject, Subject } from 'rxjs';
import { vi } from 'vitest';
import {
  ClaimItem,
  EmailPace,
  FEEDBACK_ACCESS,
  feedbackProblem,
} from '../../core/feedback-access/feedback-access';
import { FeedbackMockAccess } from '../../core/feedback-access/feedback-access.mock';
import { CLAIM_CHECKS } from '../../core/feedback-access/feedback-labels';
import { FeedbackMockStore, StoredReport } from '../../core/mock/feedback-mock-store';
import { pacificWallClockToUs } from '../../core/utils/events-date.utils';
import { AdminFeedbackPage } from './admin-feedback';
import { FeedbackQueueClaims } from './feedback-queue-claims';
import { FeedbackQueueReports } from './feedback-queue-reports';

// Wed Aug 12, 2026, 3:00 PM Pacific.
const NOW_US = pacificWallClockToUs(2026, 8, 12, 15);
const HOUR_US = 3_600_000_000;

function person(personId: number, permissions: string[]): AuthData {
  return {
    isAuth: true,
    personId,
    firstName: 'Casey',
    lastName: 'Curator',
    email: 'casey@example.com',
    createdAt: '',
    isAdmin: false,
    roles: [],
    permissions,
    mustChangePassword: false,
  };
}

const EVENTS_CURATOR = person(4, ['manage_events']);
const GUIDE_CURATOR = person(5, ['manage_guide']);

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
    from_member: false,
    from_owner: false,
    source: 'site',
    status: 'new',
    reviewed_us: null,
    verified_stamped: false,
    created_us: NOW_US - id * HOUR_US,
    updated_us: NOW_US - id * HOUR_US,
    target_type: 'venue',
    target_id: 1,
    target_name: 'The Lantern Room',
    target_path: '/guide/venues/by-id/1',
    review_notes: '',
    reviewed_by_person_id: null,
    person_id: null,
    ...extra,
  };
}

function claim(id: number, extra: Partial<ClaimItem> = {}): ClaimItem {
  return {
    id,
    relationship: 'owner',
    how_to_verify: '- Call the number on its website',
    status: 'pending',
    review_notes: '',
    reviewed_us: null,
    created_us: NOW_US - id * HOUR_US,
    updated_us: NOW_US - id * HOUR_US,
    target_type: 'series',
    target_id: 11,
    target_name: 'Bear Happy Hour',
    target_path: '/events/series/bear-happy-hour',
    person_id: 7,
    claimant_name: 'Pat Member',
    claimant_email: 'pat@example.com',
    reviewed_by_person_id: null,
    ...extra,
  };
}

async function render<T>(
  component: Type<T>,
  authData: AuthData = EVENTS_CURATOR,
  seed: (store: FeedbackMockStore) => void = () => undefined,
) {
  TestBed.configureTestingModule({
    imports: [component],
    providers: [
      provideNoopAnimations(),
      provideRouter([]),
      { provide: AuthService, useValue: { authData, authData$: new BehaviorSubject(authData) } },
      { provide: FEEDBACK_ACCESS, useClass: FeedbackMockAccess },
      // A real toast's snack bar holds whenStable() open until it closes.
      { provide: ToastService, useValue: { success: vi.fn(), error: vi.fn() } },
    ],
  });
  const store = TestBed.inject(FeedbackMockStore);
  seed(store);
  const fixture: ComponentFixture<T> = TestBed.createComponent(component);
  await settle(fixture);
  const element = fixture.nativeElement as HTMLElement;
  const row = (id: number) => element.querySelector<HTMLElement>(`[data-id="${id}"]`);
  const act = async (action: () => void) => {
    action();
    await settle(fixture);
  };
  return { fixture, element, store, row, act, toast: TestBed.inject(ToastService) };
}

async function settle(fixture: ComponentFixture<unknown>): Promise<void> {
  fixture.detectChanges();
  await fixture.whenStable();
  fixture.detectChanges();
}

function text(element: Element | null | undefined): string {
  return element?.textContent?.replace(/\s+/g, ' ').trim() ?? '';
}

function button(within: Element, label: string): HTMLButtonElement {
  const found = Array.from(within.querySelectorAll('button')).find(
    (entry) => text(entry) === label,
  );
  if (!found) throw new Error(`No "${label}" button`);
  return found;
}

function labels(within: Element, selector: string): string[] {
  return Array.from(within.querySelectorAll(selector)).map(text);
}

function type(field: HTMLTextAreaElement | HTMLInputElement, value: string): void {
  field.value = value;
  field.dispatchEvent(new Event('input'));
}

function checkbox(within: Element, label: string): HTMLInputElement {
  const found = Array.from(within.querySelectorAll('mat-checkbox')).find(
    (entry) => text(entry) === label,
  );
  if (!found) throw new Error(`No "${label}" checkbox`);
  return found.querySelector('input')!;
}

describe('Admin feedback', () => {
  beforeEach(() => {
    vi.useFakeTimers({ toFake: ['Date'] });
    vi.setSystemTime(new Date(NOW_US / 1000));
  });
  afterEach(() => {
    vi.useRealTimers();
    vi.restoreAllMocks();
  });

  describe('the page', () => {
    it('saves "Email me about new items" at once', async () => {
      const { element, store, act, toast } = await render(AdminFeedbackPage);
      expect(text(element.querySelector('h1'))).toBe('Feedback');
      const paces = element.querySelector('.admin-feedback__paces')!;
      expect(labels(paces, 'mat-radio-button')).toEqual([
        'Each one',
        'At most hourly',
        'At most daily',
        "Never (I'll check the site)",
      ]);
      const inputs = paces.querySelectorAll<HTMLInputElement>('input[type="radio"]');
      expect(inputs[1].checked).toBe(true);
      await act(() => inputs[2].click());
      expect(store.paces.get(4)).toBe('daily');
      expect(toast.success).toHaveBeenCalledWith('Saved.');
    });

    it('puts the choice back when it fails to save', async () => {
      const { element, act, toast } = await render(AdminFeedbackPage);
      // The failure comes back later, as a real request's would.
      const response = new Subject<EmailPace>();
      vi.spyOn(TestBed.inject(FEEDBACK_ACCESS), 'setEmailPace').mockReturnValue(response);
      const inputs = element.querySelectorAll<HTMLInputElement>(
        '.admin-feedback__paces input[type="radio"]',
      );
      await act(() => inputs[0].click());
      expect(inputs[0].checked).toBe(true);
      expect(inputs[1].disabled).toBe(true);
      await act(() => response.error(feedbackProblem(500, '', '', 'Something went wrong.')));
      expect(toast.error).toHaveBeenCalledWith('Something went wrong.');
      expect(inputs[1].checked).toBe(true);
      expect(inputs[1].disabled).toBe(false);
    });

    it('tells events curators that photo-removal requests still email them at once', async () => {
      const events = await render(AdminFeedbackPage, EVENTS_CURATOR);
      expect(text(events.element.querySelector('.admin-feedback__photo-note'))).toBe(
        'Photo-removal requests still email you at once.',
      );
      TestBed.resetTestingModule();
      const guide = await render(AdminFeedbackPage, GUIDE_CURATOR);
      expect(guide.element.querySelector('.admin-feedback__photo-note')).toBeNull();
    });
  });

  describe('Reports & tips', () => {
    const seed = (store: FeedbackMockStore) => {
      store.reports.push(
        report(1, { reply_email: 'pat@example.com', from_member: true, person_id: 7 }),
        report(2, {
          kind: 'owner_update',
          message: 'We meet on Fridays now.',
          from_member: true,
          from_owner: true,
          person_id: 8,
          target_type: 'series',
          target_id: 11,
          target_name: 'Bear Happy Hour',
          target_path: '/events/series/bear-happy-hour',
          page_path: '/events/series/bear-happy-hour',
        }),
        report(3, {
          kind: 'photo_removal',
          photo: 'The second photo',
          message: "I'm in it.",
          target_type: 'event',
          target_id: 103,
          target_name: 'Trivia Night',
          target_path: '/events/103',
          page_path: '/events/103',
        }),
        report(4, { status: 'resolved', reviewed_us: NOW_US, review_notes: 'Fixed the hours.' }),
        report(5, {
          kind: 'tip',
          message: 'A new bookshop on 5th.',
          source: 'newsletter',
          target_type: '',
          target_id: null,
          target_name: '',
          target_path: '',
          page_path: '',
          page_title: '',
        }),
        report(6, {
          target_type: 'organization',
          target_id: 302,
          target_name: 'Harbor Voices Chorus',
          target_path: '/guide/orgs/harbor-voices-chorus',
        }),
        // AD1: a series' gallery is in the series editor, not Manage Data.
        report(7, {
          kind: 'photo_removal',
          photo: 'The first photo',
          target_type: 'series',
          target_id: 11,
          target_name: 'Bear Happy Hour',
          target_path: '/events/series/bear-happy-hour',
          page_path: '/events/series/bear-happy-hour',
        }),
      );
    };

    it('lists the new items the curator can act on, with who sent each', async () => {
      const { row } = await render(FeedbackQueueReports, EVENTS_CURATOR, seed);
      // An events curator doesn't see the organization (guide only), and New
      // leaves out the resolved one.
      expect(row(4)).toBeNull();
      expect(row(6)).toBeNull();

      expect(text(row(1)!.querySelector('h2'))).toBe('The Lantern Room');
      expect(row(1)!.querySelector('h2 a')?.getAttribute('href')).toBe('/guide/venues/by-id/1');
      expect(text(row(1)!.querySelector('.feedback-queue__status'))).toBe('Waiting for a look');
      expect(text(row(1))).toContain("It's closed · Venue · Sent");
      expect(text(row(1)!.querySelector('.feedback-queue__from'))).toBe('From a member');
      expect(row(1)!.querySelector('a[href="mailto:pat@example.com"]')).not.toBeNull();

      expect(text(row(2)!.querySelector('.feedback-queue__from'))).toBe("From the listing's owner");

      expect(text(row(3)!.querySelector('.feedback-queue__photo'))).toBe('Photo: The second photo');
      expect(text(row(3))).toContain('Take the photo down in the event editor, then resolve this.');
      expect(row(3)!.querySelector('a[href="/admin/events?edit=103"]')).not.toBeNull();
      expect(text(row(7))).toContain(
        'Take the photo down in the series editor, then resolve this.',
      );
      expect(row(7)!.querySelector('a[href="/admin/edit/series/11"]')).not.toBeNull();
      expect(row(7)!.querySelector('a[href^="/admin/tables"]')).toBeNull();

      expect(text(row(5)!.querySelector('h2'))).toBe('A tip');
      expect(text(row(5)!.querySelector('.feedback-queue__from'))).toBe('From the newsletter');
    });

    it('filters by status and to members only', async () => {
      const { element, row, act } = await render(FeedbackQueueReports, EVENTS_CURATOR, seed);
      const toggle = (label: string) =>
        Array.from(element.querySelectorAll('mat-button-toggle'))
          .find((entry) => text(entry) === label)!
          .querySelector('button')!;
      await act(() => toggle('Done').click());
      expect(row(1)).toBeNull();
      expect(text(row(4)!.querySelector('.feedback-queue__status'))).toBe('Done');
      expect(text(row(4)!.querySelector('.feedback-queue__note'))).toBe('Fixed the hours.');
      expect(row(4)!.querySelectorAll('button')).toHaveLength(0);

      await act(() => toggle('All').click());
      await act(() => element.querySelector<HTMLButtonElement>('mat-slide-toggle button')!.click());
      expect(row(1)).not.toBeNull();
      expect(row(2)).not.toBeNull();
      expect(row(3)).toBeNull();
      expect(row(5)).toBeNull();
    });

    it('resolves with the verified stamp and lets them know', async () => {
      const { row, store, act, toast } = await render(FeedbackQueueReports, EVENTS_CURATOR, seed);
      await act(() => button(row(1)!, 'Resolve').click());
      expect(checkbox(row(1)!, 'Let them know').checked).toBe(true);
      type(row(1)!.querySelector('textarea')!, 'Called them; it closed in July.');
      await act(() =>
        checkbox(row(1)!, 'I checked the facts: mark the listing verified today').click(),
      );
      await act(() => button(row(1)!, 'Resolve it').click());
      expect(store.reports.find((each) => each.id === 1)).toMatchObject({
        status: 'resolved',
        review_notes: 'Called them; it closed in July.',
        verified_stamped: true,
      });
      expect(toast.success).toHaveBeenCalledWith('Resolved. We let them know.');
      expect(text(row(1)!.querySelector('.feedback-queue__status'))).toBe('Done');
      expect(text(row(1))).toContain('Marked verified');
    });

    it('offers the stamp only when resolving a listing, and "Let them know" only with someone to tell', async () => {
      const { row, store, act, toast } = await render(FeedbackQueueReports, EVENTS_CURATOR, seed);
      await act(() => button(row(1)!, 'Dismiss').click());
      expect(labels(row(1)!, 'mat-checkbox')).toEqual(['Let them know']);
      await act(() => button(row(1)!, 'Cancel').click());

      // An event keeps no verified date, and a signed-out request with no
      // address has no one to tell.
      await act(() => button(row(3)!, 'Resolve').click());
      expect(labels(row(3)!, 'mat-checkbox')).toEqual([]);
      await act(() => button(row(3)!, 'Resolve it').click());
      expect(store.reports.find((each) => each.id === 3)?.status).toBe('resolved');
      expect(toast.success).toHaveBeenCalledWith('Resolved.');
    });

    // Found in the 12/5 live walkthrough: a member's report about a health
    // listing is "From a member" but tied to no one, so there's no one to tell.
    it('offers "Let them know" by whether there is someone to tell, not by "From a member"', async () => {
      const { row, act } = await render(FeedbackQueueReports, EVENTS_CURATOR, (store) => {
        store.reports.push(report(7, { from_member: true, person_id: null }));
      });
      expect(text(row(7)!.querySelector('.feedback-queue__from'))).toBe('From a member');
      await act(() => button(row(7)!, 'Dismiss').click());
      expect(labels(row(7)!, 'mat-checkbox')).toEqual([]);
    });

    it('adds a tip that came by email', async () => {
      const { element, store, act, toast } = await render(
        FeedbackQueueReports,
        EVENTS_CURATOR,
        seed,
      );
      await act(() => button(element, 'Add a tip').click());
      const form = element.querySelector<HTMLElement>('.feedback-queue__tip-form')!;
      await act(() => button(form, 'Add it').click());
      expect(text(form.querySelector('[data-field="message"]'))).toBe('What was the tip?');
      await act(() => form.querySelectorAll<HTMLInputElement>('mat-radio-button input')[1].click());
      type(form.querySelector('textarea')!, 'The bakery on Pine reopened.');
      type(form.querySelector('input[type="email"]')!, 'sam@example.com');
      await act(() => button(form, 'Add it').click());
      const tip = store.reports.find((each) => each.message === 'The bakery on Pine reopened.')!;
      expect(tip).toMatchObject({ kind: 'tip', source: 'email', reply_email: 'sam@example.com' });
      expect(toast.success).toHaveBeenCalledWith('Tip added.');
      expect(element.querySelector('.feedback-queue__tip-form')).toBeNull();
      expect(text(element.querySelector(`[data-id="${tip.id}"] .feedback-queue__from`))).toBe(
        'By email',
      );
    });
  });

  describe('Claims', () => {
    const seed = (store: FeedbackMockStore) => {
      store.claims.push(
        claim(1),
        claim(2, {
          status: 'approved',
          target_type: 'venue',
          target_id: 1,
          target_name: 'The Lantern Room',
          target_path: '/guide/venues/by-id/1',
        }),
        claim(3, {
          target_type: 'organization',
          target_id: 302,
          target_name: 'Harbor Voices Chorus',
          target_path: '/guide/orgs/harbor-voices-chorus',
        }),
        claim(4, {
          status: 'rejected',
          review_notes: "We couldn't reach them.",
          reviewed_us: NOW_US,
        }),
      );
    };

    it('shows who claims what and how to check, and approves with notes', async () => {
      const { row, store, act, toast } = await render(FeedbackQueueClaims, EVENTS_CURATOR, seed);
      expect(row(3)).toBeNull();
      expect(row(2)).toBeNull();
      expect(text(row(1)!.querySelector('h2'))).toBe('Bear Happy Hour');
      expect(text(row(1)!.querySelector('.feedback-queue__claimant'))).toBe(
        'Pat Member (pat@example.com) · I own it',
      );
      expect(text(row(1)!.querySelector('.feedback-queue__message'))).toBe(
        '- Call the number on its website',
      );
      await act(() => button(row(1)!, 'Approve').click());
      type(row(1)!.querySelector('textarea')!, 'Called the bar; they confirmed.');
      await act(() => button(row(1)!, 'Approve it').click());
      expect(store.claims[0]).toMatchObject({
        status: 'approved',
        review_notes: 'Called the bar; they confirmed.',
      });
      expect(toast.success).toHaveBeenCalledWith("Approved. We've emailed them.");
      expect(text(row(1)!.querySelector('.feedback-queue__status'))).toBe('Approved');
      expect(labels(row(1)!, 'button')).toEqual(['End it']);
    });

    // Found in the 12/5 live walkthrough: the stored "- " lines showed as typed.
    it('lists the ways to check, with the note under them', async () => {
      const { row } = await render(FeedbackQueueClaims, EVENTS_CURATOR, (store) => {
        store.claims.push(
          claim(1, {
            how_to_verify: `- ${CLAIM_CHECKS[0]}\n- ${CLAIM_CHECKS[2]}\nI run the sign-ups.`,
          }),
        );
      });
      expect(labels(row(1)!, '.feedback-queue__checks li')).toEqual([
        CLAIM_CHECKS[0],
        CLAIM_CHECKS[2],
      ]);
      expect(text(row(1)!.querySelector('.feedback-queue__message'))).toBe('I run the sign-ups.');
    });

    it('declines a pending claim', async () => {
      const { row, store, act } = await render(FeedbackQueueClaims, EVENTS_CURATOR, seed);
      await act(() => button(row(1)!, 'Decline').click());
      await act(() => button(row(1)!, 'Decline it').click());
      expect(store.claims[0].status).toBe('rejected');
    });

    it('ends an approved claim, and keeps a decided one with its note', async () => {
      const { element, row, store, act } = await render(FeedbackQueueClaims, EVENTS_CURATOR, seed);
      await act(() =>
        Array.from(element.querySelectorAll('mat-button-toggle'))
          .find((entry) => text(entry) === 'All')!
          .querySelector('button')!
          .click(),
      );
      expect(text(row(4)!.querySelector('.feedback-queue__note'))).toBe("We couldn't reach them.");
      expect(row(4)!.querySelectorAll('button')).toHaveLength(0);
      await act(() => button(row(2)!, 'End it').click());
      type(row(2)!.querySelector('textarea')!, 'They sold the bar.');
      await act(() => button(row(2)!, 'End it').click());
      expect(store.claims[1]).toMatchObject({
        status: 'revoked',
        review_notes: 'They sold the bar.',
      });
    });
  });
});
