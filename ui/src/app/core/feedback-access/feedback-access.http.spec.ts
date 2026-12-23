import { provideHttpClient } from '@angular/common/http';
import { HttpTestingController, provideHttpClientTesting } from '@angular/common/http/testing';
import { TestBed } from '@angular/core/testing';
import { firstValueFrom } from 'rxjs';
import { HONUWARE_API_BASE } from '@honuware/ui/access';
import { ReportRequest } from './feedback-access';
import { FeedbackHttpAccess, normalizeClaim, normalizeReport, queueQueryString } from './feedback-access.http';

function setUp() {
  TestBed.configureTestingModule({
    providers: [
      provideHttpClient(),
      provideHttpClientTesting(),
      { provide: HONUWARE_API_BASE, useValue: '/api' },
      FeedbackHttpAccess,
    ],
  });
  return {
    access: TestBed.inject(FeedbackHttpAccess),
    http: TestBed.inject(HttpTestingController),
  };
}

const REPORT: ReportRequest = {
  kind: 'closed',
  target_type: 'venue',
  target_id: 4,
  page_path: '/guide/venues/by-id/4',
  page_title: 'The Cuff',
  message: 'It closed last month.',
  effective_date_us: 1_790_000_000_000_000,
  reply_email: '',
  website: '',
};

const REPORT_ROW = {
  id: 12,
  kind: 'closed',
  page_path: '/guide/venues/by-id/4',
  page_title: 'The Cuff',
  message: 'It closed last month.',
  photo: '',
  effective_date_us: null,
  reply_email: '',
  from_member: true,
  from_owner: false,
  source: 'site',
  status: 'new',
  reviewed_us: null,
  verified_stamped: false,
  created_us: 100,
  updated_us: 100,
  target_type: 'venue',
  target_id: 4,
  target_name: 'The Cuff',
  target_path: '/guide/venues/by-id/4',
};

describe('FeedbackHttpAccess', () => {
  afterEach(() => TestBed.inject(HttpTestingController).verify());

  it('reads the policy, defaulting what is missing', async () => {
    const { access, http } = setUp();
    const policy = firstValueFrom(access.getPolicy());
    const request = http.expectOne('/api/listing_reports/policy');
    expect(request.request.method).toBe('GET');
    expect(request.request.withCredentials).toBe(true);
    request.flush({ accepts_signed_out: false, message_max_length: 1500 });
    expect(await policy).toEqual({ accepts_signed_out: false, message_max_length: 1500 });

    const defaulted = firstValueFrom(access.getPolicy());
    http.expectOne('/api/listing_reports/policy').flush({});
    expect(await defaulted).toEqual({ accepts_signed_out: true, message_max_length: 2000 });
  });

  it('sends a signed-out report to the public route and a member’s to /mine', async () => {
    const { access, http } = setUp();
    const signedOut = firstValueFrom(access.sendReport(REPORT, false));
    const publicRequest = http.expectOne('/api/listing_reports');
    expect(publicRequest.request.method).toBe('POST');
    expect(publicRequest.request.body).toEqual(REPORT);
    publicRequest.flush({ sent: true, kept_with_account: false });
    expect(await signedOut).toEqual({ kept_with_account: false });

    const member = firstValueFrom(access.sendReport(REPORT, true));
    const mineRequest = http.expectOne('/api/listing_reports/mine');
    expect(mineRequest.request.method).toBe('POST');
    mineRequest.flush({ sent: true, kept_with_account: true });
    expect(await member).toEqual({ kept_with_account: true });

    // An older server's answer, without the flag, never promises a listing.
    const older = firstValueFrom(access.sendReport(REPORT, true));
    http.expectOne('/api/listing_reports/mine').flush({ sent: true });
    expect(await older).toEqual({ kept_with_account: false });
  });

  it('turns a problem body into a FeedbackProblem', async () => {
    const { access, http } = setUp();
    const result = firstValueFrom(access.sendReport(REPORT, false));
    http.expectOne('/api/listing_reports').flush(
      { status: 429, detail: 'Too many reports from here', error_code: 'RATE_LIMITED' },
      { status: 429, statusText: 'Too Many Requests' },
    );
    await expect(result).rejects.toEqual({
      status: 429,
      error_code: 'RATE_LIMITED',
      field: '',
      detail: 'Too many reports from here',
    });
  });

  it('reads, edits and withdraws the member’s own reports', async () => {
    const { access, http } = setUp();
    const mine = firstValueFrom(access.getMyReports());
    http.expectOne('/api/listing_reports/mine').flush({ items: [REPORT_ROW] });
    const [report] = await mine;
    expect(report.target_name).toBe('The Cuff');
    expect(report.effective_date_us).toBeNull();
    expect(report.review_notes).toBeUndefined();

    const edited = firstValueFrom(access.updateMyReport(12, { kind: 'moved', message: 'Pike Street now.' }));
    const patch = http.expectOne('/api/listing_reports/12');
    expect(patch.request.method).toBe('PATCH');
    expect(patch.request.body).toEqual({ kind: 'moved', message: 'Pike Street now.' });
    patch.flush({ ...REPORT_ROW, kind: 'moved', message: 'Pike Street now.' });
    expect((await edited).kind).toBe('moved');

    const withdrawn = firstValueFrom(access.deleteMyReport(12));
    const deletion = http.expectOne('/api/listing_reports/12');
    expect(deletion.request.method).toBe('DELETE');
    deletion.flush({ deleted: true });
    await withdrawn;
  });

  it('claims, edits and lets go of a listing', async () => {
    const { access, http } = setUp();
    const claimRow = {
      id: 3,
      relationship: 'owner',
      how_to_verify: 'Call the bar.',
      status: 'pending',
      review_notes: '',
      reviewed_us: null,
      created_us: 1,
      updated_us: 1,
      target_type: 'organization',
      target_id: 2,
      target_name: 'Rain City League',
      target_path: '/guide/orgs/rain-city-league',
    };
    const claimed = firstValueFrom(
      access.claim({ target_type: 'organization', target_id: 2, relationship: 'owner', how_to_verify: 'Call the bar.' }),
    );
    const post = http.expectOne('/api/listing_claims');
    expect(post.request.method).toBe('POST');
    post.flush(claimRow);
    const claim = await claimed;
    expect(claim.target_path).toBe('/guide/orgs/rain-city-league');
    expect(claim.target_withheld).toBeUndefined();
    expect(normalizeClaim({ id: 1, target_withheld: true }).target_withheld).toBe(true);
    expect(claim.claimant_email).toBeUndefined();

    const edited = firstValueFrom(access.updateMyClaim(3, 'organizer', ''));
    const patch = http.expectOne('/api/listing_claims/3');
    expect(patch.request.body).toEqual({ relationship: 'organizer', how_to_verify: '' });
    patch.flush({ ...claimRow, relationship: 'organizer' });
    expect((await edited).relationship).toBe('organizer');

    const gone = firstValueFrom(access.deleteMyClaim(3));
    http.expectOne('/api/listing_claims/3').flush({ deleted: true });
    await gone;
  });

  it('builds the queue query and reads the curator’s view', async () => {
    expect(queueQueryString({})).toBe('');
    expect(queueQueryString({ status: 'new', members_only: true, limit: 50, offset: 0 })).toBe(
      '?status=new&members_only=true&limit=50&offset=0',
    );
    const { access, http } = setUp();
    const queue = firstValueFrom(access.getQueueReports({ status: 'resolved' }));
    http
      .expectOne('/api/admin/feedback/reports?status=resolved')
      .flush({ items: [{ ...REPORT_ROW, review_notes: 'Checked.', reviewed_by_person_id: 9, can_notify: true }] });
    const [row] = await queue;
    expect(row.review_notes).toBe('Checked.');
    expect(row.reviewed_by_person_id).toBe(9);
    expect(row.can_notify).toBe(true);
  });

  it('resolves a report and reviews a claim', async () => {
    const { access, http } = setUp();
    const resolved = firstValueFrom(
      access.resolveReport(12, { outcome: 'resolved', notes: '', stamp_verified: true, notify: false }),
    );
    const resolve = http.expectOne('/api/admin/feedback/reports/12/resolve');
    expect(resolve.request.body).toEqual({ outcome: 'resolved', notes: '', stamp_verified: true, notify: false });
    resolve.flush({ id: 12, status: 'resolved', emailed: false });
    expect(await resolved).toEqual({ id: 12, status: 'resolved', emailed: false });

    const reviewed = firstValueFrom(access.reviewClaim(3, 'approve', 'Domain matches.'));
    const review = http.expectOne('/api/admin/feedback/claims/3/review');
    expect(review.request.body).toEqual({ decision: 'approve', notes: 'Domain matches.' });
    review.flush({ id: 3, status: 'approved', emailed: true });
    expect((await reviewed).emailed).toBe(true);

    const claims = firstValueFrom(access.getQueueClaims('pending'));
    http.expectOne('/api/admin/feedback/claims?status=pending').flush({
      items: [{ id: 3, status: 'pending', claimant_email: 'owner@example.com', claimant_name: 'Owen Owner', person_id: 5 }],
    });
    expect((await claims)[0].claimant_email).toBe('owner@example.com');
  });

  it('adds a hand tip and reads the summary', async () => {
    const { access, http } = setUp();
    const tip = firstValueFrom(access.addHandTip({ source: 'newsletter', message: 'A league starts.', reply_email: '' }));
    const post = http.expectOne('/api/admin/feedback/reports');
    expect(post.request.method).toBe('POST');
    post.flush({ ...REPORT_ROW, kind: 'tip', source: 'newsletter', target_type: '', target_id: null });
    const added = await tip;
    expect(added.source).toBe('newsletter');
    expect(added.target_id).toBeNull();

    const summary = firstValueFrom(access.getSummary());
    http.expectOne('/api/admin/feedback/summary').flush({ new_reports: 3, pending_claims: 1 });
    expect(await summary).toEqual({ new_reports: 3, pending_claims: 1 });
  });

  it('reads and sets the caller’s email pace', async () => {
    const { access, http } = setUp();
    const pace = firstValueFrom(access.getEmailPace());
    http.expectOne('/api/admin/feedback/email_pace').flush({ pace: 'daily' });
    expect(await pace).toBe('daily');

    const saved = firstValueFrom(access.setEmailPace('none'));
    const put = http.expectOne('/api/admin/feedback/email_pace');
    expect(put.request.method).toBe('PUT');
    expect(put.request.body).toEqual({ pace: 'none' });
    put.flush({ pace: 'none' });
    expect(await saved).toBe('none');
  });

  it('reads and saves the settings', async () => {
    const { access, http } = setUp();
    const number = (value: number) => ({ value, default: value, min: 1, max: 5000 });
    const reply = {
      feedback_keep_days: { value: 90, default: 365, min: 30, max: 1825 },
      feedback_accept_signed_out: { value: false, default: true },
      feedback_message_max_length: number(2000),
      feedback_signed_out_visitor_hourly: number(5),
      feedback_signed_out_site_hourly: number(60),
      feedback_member_hourly: number(20),
    };
    const saved = firstValueFrom(access.saveSettings({ feedback_keep_days: 90, feedback_accept_signed_out: false }));
    const patch = http.expectOne('/api/admin/feedback/settings');
    expect(patch.request.method).toBe('PATCH');
    expect(patch.request.body).toEqual({ feedback_keep_days: 90, feedback_accept_signed_out: false });
    patch.flush(reply);
    const settings = await saved;
    expect(settings.feedback_keep_days.value).toBe(90);
    expect(settings.feedback_accept_signed_out.value).toBe(false);

    const refused = firstValueFrom(access.saveSettings({ feedback_keep_days: 10 }));
    http.expectOne('/api/admin/feedback/settings').flush(
      { detail: 'feedback_keep_days is outside its allowed range', error_code: 'KEEP_DAYS_OUT_OF_RANGE', field: 'feedback_keep_days' },
      { status: 400, statusText: 'Bad Request' },
    );
    await expect(refused).rejects.toMatchObject({ error_code: 'KEEP_DAYS_OUT_OF_RANGE', field: 'feedback_keep_days' });
  });
});

describe('normalizeReport', () => {
  it('normalizes a tip with no target', () => {
    const tip = normalizeReport({ id: 1, kind: 'tip', target_type: '', target_id: null });
    expect(tip.target_type).toBe('');
    expect(tip.target_id).toBeNull();
    expect(tip.status).toBe('new');
    expect(tip.source).toBe('site');
  });
});
