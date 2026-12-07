import { TestBed } from '@angular/core/testing';
import { firstValueFrom } from 'rxjs';
import { AuthData, AuthService } from '@honuware/ui/auth';
import { FeedbackMockStore } from '../mock/feedback-mock-store';
import { ReportRequest } from './feedback-access';
import { FeedbackMockAccess } from './feedback-access.mock';

const SIGNED_OUT: AuthData = { isAuth: false };

function person(personId: number, extra: { isAdmin?: boolean; permissions?: string[] } = {}): AuthData {
  return {
    isAuth: true,
    personId,
    firstName: 'Pat',
    lastName: 'Person',
    email: `person${personId}@example.com`,
    createdAt: '',
    isAdmin: extra.isAdmin ?? false,
    roles: [],
    permissions: extra.permissions ?? [],
    mustChangePassword: false,
  };
}

// The access reads the auth snapshot on each call, so a test switches who's
// signed in by replacing it.
function setUp() {
  const auth = { authData: SIGNED_OUT as AuthData };
  TestBed.configureTestingModule({
    providers: [{ provide: AuthService, useValue: auth }, FeedbackMockAccess],
  });
  return {
    access: TestBed.inject(FeedbackMockAccess),
    store: TestBed.inject(FeedbackMockStore),
    signIn: (authData: AuthData) => (auth.authData = authData),
  };
}

function report(overrides: Partial<ReportRequest> = {}): ReportRequest {
  return {
    kind: 'closed',
    target_type: 'venue',
    target_id: 4,
    page_path: '/guide/venues/by-id/4',
    page_title: 'The Cuff',
    message: 'It closed last month.',
    reply_email: '',
    website: '',
    ...overrides,
  };
}

describe('FeedbackMockAccess', () => {
  afterEach(() => vi.useRealTimers());

  it('takes a signed-out report as no one, and drops the honeypot’s', async () => {
    const { access, store } = setUp();
    await firstValueFrom(access.sendReport(report(), false));
    await firstValueFrom(access.sendReport(report({ website: 'spam.example' }), false));
    expect(store.reports).toHaveLength(1);
    expect(store.reports[0].person_id).toBeNull();
    expect(store.reports[0].from_member).toBe(false);
    expect(store.reports[0].target_name).toBe('The Cuff');
  });

  it('refuses with the server’s words', async () => {
    const { access } = setUp();
    await expect(firstValueFrom(access.sendReport(report({ message: ' ' }), false))).rejects.toMatchObject({
      status: 400,
      error_code: 'REQUIRED',
      field: 'message',
      detail: 'Tell us what you noticed.',
    });
    await expect(
      firstValueFrom(access.sendReport(report({ kind: 'out_of_date', effective_date_us: 5 }), false)),
    ).rejects.toMatchObject({ error_code: 'BAD_DATE', field: 'effective_date_us' });
    await expect(
      firstValueFrom(access.sendReport(report({ page_path: 'https://elsewhere.example/' }), false)),
    ).rejects.toMatchObject({ error_code: 'BAD_PAGE' });
    await expect(
      firstValueFrom(access.sendReport(report({ kind: 'tip' }), false)),
    ).rejects.toMatchObject({ error_code: 'BAD_TARGET' });
    await expect(
      firstValueFrom(access.sendReport(report({ reply_email: 'not an address' }), false)),
    ).rejects.toMatchObject({ error_code: 'BAD_EMAIL', field: 'reply_email' });
  });

  it('follows the signed-out switch and the hourly limit', async () => {
    vi.useFakeTimers({ toFake: ['Date'] });
    vi.setSystemTime(new Date('2026-12-04T12:00:00Z'));
    const { access, store } = setUp();
    store.save({ feedback_signed_out_visitor_hourly: 2 });
    await firstValueFrom(access.sendReport(report(), false));
    await firstValueFrom(access.sendReport(report(), false));
    await expect(firstValueFrom(access.sendReport(report(), false))).rejects.toMatchObject({
      status: 429,
      error_code: 'RATE_LIMITED',
    });
    vi.setSystemTime(new Date('2026-12-04T13:00:01Z'));
    await firstValueFrom(access.sendReport(report(), false));

    store.save({ feedback_accept_signed_out: false });
    expect((await firstValueFrom(access.getPolicy())).accepts_signed_out).toBe(false);
    await expect(firstValueFrom(access.sendReport(report(), false))).rejects.toMatchObject({
      status: 401,
      error_code: 'SIGN_IN_REQUIRED',
    });
  });

  it('lets a member edit and withdraw their own, while it’s new', async () => {
    const { access, signIn } = setUp();
    signIn(person(7));
    await firstValueFrom(access.sendReport(report(), true));
    const [mine] = await firstValueFrom(access.getMyReports());
    expect(mine.from_member).toBe(true);
    expect('review_notes' in mine).toBe(false);

    const edited = await firstValueFrom(access.updateMyReport(mine.id, { kind: 'moved', message: 'Pike St now.' }));
    expect(edited.kind).toBe('moved');
    await expect(
      firstValueFrom(access.updateMyReport(mine.id, { kind: 'owner_update', message: 'x' })),
    ).rejects.toMatchObject({ error_code: 'BAD_KIND' });

    signIn(person(8));
    await expect(firstValueFrom(access.deleteMyReport(mine.id))).rejects.toMatchObject({ status: 404 });
    signIn(person(7));
    await firstValueFrom(access.deleteMyReport(mine.id));
    expect(await firstValueFrom(access.getMyReports())).toEqual([]);
  });

  it('needs an approved claim for an owner’s update', async () => {
    const { access, signIn } = setUp();
    signIn(person(7));
    const ownerUpdate = report({ kind: 'owner_update', message: 'New hours.' });
    await expect(firstValueFrom(access.sendReport(ownerUpdate, true))).rejects.toMatchObject({
      status: 403,
      error_code: 'NOT_OWNER',
    });
    const claim = await firstValueFrom(
      access.claim({ target_type: 'venue', target_id: 4, relationship: 'owner', how_to_verify: '' }),
    );
    expect(claim.status).toBe('pending');
    expect(claim.claimant_email).toBeUndefined();
    await expect(
      firstValueFrom(access.claim({ target_type: 'venue', target_id: 4, relationship: 'staff', how_to_verify: '' })),
    ).rejects.toMatchObject({ error_code: 'ALREADY_CLAIMED' });

    signIn(person(1, { permissions: ['manage_guide'] }));
    const [queued] = await firstValueFrom(access.getQueueClaims('pending'));
    expect(queued.claimant_email).toBe('person7@example.com');
    await firstValueFrom(access.reviewClaim(claim.id, 'approve', 'Called the bar.'));

    signIn(person(7));
    await firstValueFrom(access.sendReport(ownerUpdate, true));
    const [mine] = await firstValueFrom(access.getMyClaims());
    expect(mine.status).toBe('approved');
    expect(mine.review_notes).toBe('Called the bar.');
  });

  it('shows each curator only their domains', async () => {
    const { access, signIn } = setUp();
    await firstValueFrom(access.sendReport(report({ target_type: 'event', target_id: 9, page_path: '/events/9' }), false));
    await firstValueFrom(
      access.sendReport(report({ target_type: 'organization', target_id: 2, page_path: '/guide/orgs/league' }), false),
    );
    await firstValueFrom(access.sendReport(report(), false));

    signIn(person(1, { permissions: ['manage_events'] }));
    const events = await firstValueFrom(access.getQueueReports());
    expect(events.map((each) => each.target_type).sort()).toEqual(['event', 'venue']);
    const organization = (await firstValueFrom(access.getSummary())).new_reports;
    expect(organization).toBe(2);

    signIn(person(2, { permissions: ['manage_guide'] }));
    const guide = await firstValueFrom(access.getQueueReports());
    expect(guide.map((each) => each.target_type).sort()).toEqual(['organization', 'venue']);
    const eventReport = events.find((each) => each.target_type === 'event')!;
    await expect(
      firstValueFrom(access.resolveReport(eventReport.id, { outcome: 'resolved', notes: '', stamp_verified: false, notify: false })),
    ).rejects.toMatchObject({ status: 404 });

    signIn(person(3));
    await expect(firstValueFrom(access.getQueueReports())).rejects.toMatchObject({ status: 403 });
  });

  it('resolves once, and stamps only a stampable listing', async () => {
    const { access, signIn } = setUp();
    await firstValueFrom(access.sendReport(report({ reply_email: 'visitor@example.com' }), false));
    signIn(person(1, { isAdmin: true }));
    const [venue] = await firstValueFrom(access.getQueueReports({ status: 'new' }));
    const decision = await firstValueFrom(
      access.resolveReport(venue.id, { outcome: 'resolved', notes: 'Confirmed.', stamp_verified: true, notify: true }),
    );
    expect(decision).toEqual({ id: venue.id, status: 'resolved', emailed: true });
    const [resolved] = await firstValueFrom(access.getQueueReports({ status: 'resolved' }));
    expect(resolved.verified_stamped).toBe(true);
    expect(resolved.review_notes).toBe('Confirmed.');
    await expect(
      firstValueFrom(access.resolveReport(venue.id, { outcome: 'dismissed', notes: '', stamp_verified: false, notify: false })),
    ).rejects.toMatchObject({ error_code: 'NOT_EDITABLE' });
  });

  it('adds a hand tip, keeps each curator’s pace, and guards the settings', async () => {
    const { access, signIn } = setUp();
    signIn(person(1, { permissions: ['manage_events'] }));
    const tip = await firstValueFrom(access.addHandTip({ source: 'newsletter', message: 'A new league.', reply_email: '' }));
    expect(tip.kind).toBe('tip');
    expect(tip.target_id).toBeNull();
    expect(await firstValueFrom(access.getEmailPace())).toBe('hourly');
    expect(await firstValueFrom(access.setEmailPace('daily'))).toBe('daily');
    await expect(firstValueFrom(access.getSettings())).rejects.toMatchObject({ status: 403 });

    signIn(person(2, { isAdmin: true }));
    expect(await firstValueFrom(access.getEmailPace())).toBe('hourly');
    await expect(firstValueFrom(access.saveSettings({ feedback_keep_days: 10 }))).rejects.toMatchObject({
      error_code: 'KEEP_DAYS_OUT_OF_RANGE',
      field: 'feedback_keep_days',
    });
    const saved = await firstValueFrom(access.saveSettings({ feedback_keep_days: 90 }));
    expect(saved.feedback_keep_days).toEqual({ value: 90, default: 365, min: 30, max: 1825 });
  });
});
