import { inject, Injectable } from '@angular/core';
import { Observable, of, throwError } from 'rxjs';
import { AuthData, AuthService } from '@honuware/ui/auth';
import { FeedbackMockStore, StoredReport } from '../mock/feedback-mock-store';
import { nowUs } from '../utils/events-date.utils';
import {
  CLAIM_HOW_TO_VERIFY_MAX,
  ClaimDecision,
  ClaimItem,
  ClaimRelationship,
  ClaimRequest,
  ClaimStatus,
  EmailPace,
  FEEDBACK_ALREADY_CLAIMED,
  FEEDBACK_BAD_DATE,
  FEEDBACK_BAD_EMAIL,
  FEEDBACK_BAD_KIND,
  FEEDBACK_BAD_PAGE,
  FEEDBACK_BAD_TARGET,
  FEEDBACK_BAD_VALUE,
  FEEDBACK_NOT_EDITABLE,
  FEEDBACK_NOT_FOUND,
  FEEDBACK_NOT_OWNER,
  FEEDBACK_RATE_LIMITED,
  FEEDBACK_REQUIRED,
  FEEDBACK_SIGN_IN_REQUIRED,
  FEEDBACK_TOO_LONG,
  FeedbackAccess,
  FeedbackDecision,
  feedbackProblem,
  FeedbackProblem,
  FeedbackSettings,
  FeedbackSettingsUpdate,
  FeedbackSummary,
  HandTipRequest,
  kindTakesDate,
  OWNER_KINDS,
  QueueQuery,
  REPORT_KINDS,
  REPORT_PAGE_PATH_MAX,
  REPORT_PAGE_TITLE_MAX,
  REPORT_REPLY_EMAIL_MAX,
  REVIEW_NOTES_MAX,
  ReportEdit,
  ReportItem,
  ReportKind,
  ReportPolicy,
  ReportRequest,
  SentReport,
  ResolveRequest,
  TargetType,
} from './feedback-access';

const HOUR_US = 3_600 * 1_000_000;
const CLAIMABLE: readonly TargetType[] = ['venue', 'organization', 'service_listing', 'series'];
const RELATIONSHIPS: readonly ClaimRelationship[] = ['owner', 'manager', 'organizer', 'staff', 'other'];
const PACES: readonly EmailPace[] = ['every_item', 'hourly', 'daily', 'none'];
// The server's rule: one @, something before it, a dotted domain, no spaces.
const EMAIL_PATTERN = /^[^\s@]+@[^\s@.]+(\.[^\s@.]+)+$/;

// Which permission edits a target (CM1 pin-down 10): manage_events for events
// and series, manage_guide for the guide's listings, either for venues and
// tips.
function domainsOf(targetType: TargetType | ''): { events: boolean; guide: boolean } {
  switch (targetType) {
    case 'event':
    case 'series':
      return { events: true, guide: false };
    case 'organization':
    case 'place':
    case 'service_listing':
    case 'guide_page':
      return { events: false, guide: true };
    default:
      return { events: true, guide: true };
  }
}

function groupOf(kind: string): 'report' | 'tip' | 'owner' | 'none' {
  if ((REPORT_KINDS as readonly string[]).includes(kind)) return 'report';
  if (kind === 'tip') return 'tip';
  if ((OWNER_KINDS as readonly string[]).includes(kind)) return 'owner';
  return 'none';
}

function label(targetType: TargetType, targetId: number): string {
  return `${targetType.replace('_', ' ')} #${targetId}`;
}

function fail(problem: FeedbackProblem): Observable<never> {
  return throwError(() => problem);
}

// The server's checks on what was written (report_helper.cpp CheckWords),
// with its words.
function checkWords(
  kind: ReportKind,
  message: string,
  effectiveDateUs: number | undefined,
  replyEmail: string,
  messageMax: number,
): FeedbackProblem | null {
  if (!message && kind !== 'owner_confirmed') {
    return feedbackProblem(400, FEEDBACK_REQUIRED, 'message', 'Tell us what you noticed.');
  }
  if ([...message].length > messageMax) {
    return feedbackProblem(
      400,
      FEEDBACK_TOO_LONG,
      'message',
      `Please keep your message under ${messageMax} characters.`,
    );
  }
  if (effectiveDateUs !== undefined && (!kindTakesDate(kind) || effectiveDateUs <= 0)) {
    return feedbackProblem(
      400,
      FEEDBACK_BAD_DATE,
      'effective_date_us',
      'A date only goes with "It\'s closed" or "It moved".',
    );
  }
  if (replyEmail.length > REPORT_REPLY_EMAIL_MAX) {
    return feedbackProblem(400, FEEDBACK_TOO_LONG, 'reply_email', 'That email address is too long.');
  }
  if (replyEmail && !EMAIL_PATTERN.test(replyEmail)) {
    return feedbackProblem(400, FEEDBACK_BAD_EMAIL, 'reply_email', "That doesn't look like an email address.");
  }
  return null;
}

// The sender's own view: no review fields.
function ownView(report: StoredReport): ReportItem {
  const { person_id: _person, review_notes: _notes, reviewed_by_person_id: _by, ...own } = report;
  return structuredClone(own);
}

function curatorView(report: StoredReport): ReportItem {
  const { person_id: _person, ...view } = report;
  // Offline, every account counts as confirmed.
  return { ...structuredClone(view), can_notify: report.reply_email !== '' || report.person_id !== null };
}

// Offline mock — the `local` configuration wires this so `ng serve` runs with
// no backend. Everything lives in the shared FeedbackMockStore. It runs the
// server's checks with the server's words, the signed-out switch and the
// hourly limits, the owner kinds' claim check, and each curator's domains.
// What it can't know offline: whether a service listing is a health one (so
// every report keeps its sender), an event's series (so an owner's update
// needs a claim on the event's own type and id), and listing names (a report
// names its listing by the page's title; a claim by its type and id until a
// report names it).
@Injectable()
export class FeedbackMockAccess implements FeedbackAccess {
  private auth = inject(AuthService);
  private store = inject(FeedbackMockStore);

  getPolicy(): Observable<ReportPolicy> {
    return of({
      accepts_signed_out: this.store.acceptsSignedOut,
      message_max_length: this.store.value('feedback_message_max_length'),
    });
  }

  sendReport(request: ReportRequest, asMember: boolean): Observable<SentReport> {
    if (request.website.trim()) {
      return of({ kept_with_account: false });
    }
    const personId = asMember ? this.personId() : null;
    if (asMember && personId === null) {
      return fail(feedbackProblem(401, FEEDBACK_SIGN_IN_REQUIRED, '', 'Sign in to tell us.'));
    }
    if (!asMember && !this.store.acceptsSignedOut) {
      return fail(feedbackProblem(401, FEEDBACK_SIGN_IN_REQUIRED, '', 'Sign in to tell us.'));
    }
    const kind = request.kind.trim() as ReportKind;
    const group = groupOf(kind);
    if (group === 'none') {
      return fail(
        feedbackProblem(400, kind ? FEEDBACK_BAD_KIND : FEEDBACK_REQUIRED, 'kind', 'Tell us what kind of change it is.'),
      );
    }
    const targetType = (request.target_type ?? '') as TargetType | '';
    const targetId = request.target_id ?? 0;
    if (group === 'tip' && (targetType || targetId)) {
      return fail(
        feedbackProblem(400, FEEDBACK_BAD_TARGET, 'target_type', "A tip is about something we don't list yet."),
      );
    }
    if (group !== 'tip' && (!targetType || targetId <= 0)) {
      return fail(
        feedbackProblem(
          400,
          FEEDBACK_BAD_TARGET,
          'target_type',
          "We couldn't find what this is about. It may have been removed.",
        ),
      );
    }
    const pagePath = request.page_path.trim();
    const pageTitle = request.page_title.trim();
    if (!pagePath) {
      return fail(feedbackProblem(400, FEEDBACK_REQUIRED, 'page_path', 'Which page are you on?'));
    }
    if (pagePath.length > REPORT_PAGE_PATH_MAX) {
      return fail(feedbackProblem(400, FEEDBACK_TOO_LONG, 'page_path', 'The page address is too long.'));
    }
    if (!pagePath.startsWith('/') || pagePath.startsWith('//')) {
      return fail(feedbackProblem(400, FEEDBACK_BAD_PAGE, 'page_path', "The page must be one of this site's."));
    }
    if (!pageTitle) {
      return fail(feedbackProblem(400, FEEDBACK_REQUIRED, 'page_title', 'Which page are you on?'));
    }
    if (pageTitle.length > REPORT_PAGE_TITLE_MAX) {
      return fail(feedbackProblem(400, FEEDBACK_TOO_LONG, 'page_title', 'The page title is too long.'));
    }
    const message = request.message.trim();
    const replyEmail = request.reply_email.trim();
    const refused = checkWords(
      kind,
      message,
      request.effective_date_us,
      replyEmail,
      this.store.value('feedback_message_max_length'),
    );
    if (refused) {
      return fail(refused);
    }
    if (group === 'owner') {
      if (personId === null) {
        return fail(
          feedbackProblem(401, FEEDBACK_SIGN_IN_REQUIRED, '', 'Sign in to update a listing you manage.'),
        );
      }
      if (!this.isOwner(personId, targetType, targetId)) {
        return fail(
          feedbackProblem(
            403,
            FEEDBACK_NOT_OWNER,
            '',
            "Only someone whose claim on this listing we've approved can send that.",
          ),
        );
      }
    }
    const now = nowUs();
    if (!this.withinLimits(personId, now)) {
      return fail(
        feedbackProblem(
          429,
          FEEDBACK_RATE_LIMITED,
          '',
          "You've sent several in the last hour. Please try again later, or email us.",
        ),
      );
    }
    this.store.reports.push({
      id: this.store.reportId(),
      kind,
      page_path: pagePath,
      page_title: pageTitle,
      message,
      photo: '',
      effective_date_us: request.effective_date_us ?? null,
      reply_email: replyEmail,
      from_member: personId !== null,
      from_owner: group === 'owner',
      source: 'site',
      status: 'new',
      reviewed_us: null,
      verified_stamped: false,
      created_us: now,
      updated_us: now,
      target_type: targetType,
      target_id: targetType ? targetId : null,
      target_name: targetType ? pageTitle : '',
      target_path: targetType ? pagePath : '',
      review_notes: '',
      reviewed_by_person_id: null,
      person_id: personId,
    });
    // Offline, every member's report keeps its sender (see above).
    return of({ kept_with_account: personId !== null });
  }

  getMyReports(): Observable<ReportItem[]> {
    const personId = this.personId();
    if (personId === null) {
      return fail(feedbackProblem(401, '', '', 'Sign in to see your contributions'));
    }
    return of(
      this.store.reports
        .filter((report) => report.person_id === personId)
        .sort((a, b) => b.created_us - a.created_us || b.id - a.id)
        .map(ownView),
    );
  }

  updateMyReport(id: number, edit: ReportEdit): Observable<ReportItem> {
    const report = this.ownReport(id);
    if (!report) {
      return fail(feedbackProblem(404, FEEDBACK_NOT_FOUND, '', "We couldn't find that report."));
    }
    if (report.status !== 'new') {
      return fail(
        feedbackProblem(400, FEEDBACK_NOT_EDITABLE, '', "We've already looked at this one, so it can't be changed."),
      );
    }
    const kind = (edit.kind?.trim() || report.kind) as ReportKind;
    if (groupOf(kind) !== groupOf(report.kind)) {
      return fail(feedbackProblem(400, FEEDBACK_BAD_KIND, 'kind', "That kind can't be changed to this one."));
    }
    const message = edit.message.trim();
    const replyEmail = (edit.reply_email ?? report.reply_email).trim();
    const refused = checkWords(
      kind,
      message,
      edit.effective_date_us,
      replyEmail,
      this.store.value('feedback_message_max_length'),
    );
    if (refused) {
      return fail(refused);
    }
    report.kind = kind;
    report.message = message;
    report.effective_date_us = edit.effective_date_us ?? null;
    report.reply_email = replyEmail;
    report.updated_us = nowUs();
    return of(ownView(report));
  }

  deleteMyReport(id: number): Observable<void> {
    const report = this.ownReport(id);
    if (!report) {
      return fail(feedbackProblem(404, FEEDBACK_NOT_FOUND, '', "We couldn't find that report."));
    }
    if (report.status !== 'new') {
      return fail(
        feedbackProblem(400, FEEDBACK_NOT_EDITABLE, '', "We've already looked at this one, so it can't be withdrawn."),
      );
    }
    this.store.reports.splice(this.store.reports.indexOf(report), 1);
    return of(undefined);
  }

  claim(request: ClaimRequest): Observable<ClaimItem> {
    const personId = this.personId();
    if (personId === null) {
      return fail(feedbackProblem(401, FEEDBACK_SIGN_IN_REQUIRED, '', 'Sign in to claim a listing.'));
    }
    if (!CLAIMABLE.includes(request.target_type) || !(request.target_id > 0)) {
      return fail(
        feedbackProblem(
          400,
          FEEDBACK_BAD_TARGET,
          'target_type',
          'You can claim a venue, an organization, a service, or a series.',
        ),
      );
    }
    const refused = checkClaim(request.relationship, request.how_to_verify);
    if (refused) {
      return fail(refused);
    }
    const live = this.store.claims.find(
      (claim) =>
        claim.person_id === personId &&
        claim.target_type === request.target_type &&
        claim.target_id === request.target_id &&
        (claim.status === 'pending' || claim.status === 'approved'),
    );
    if (live) {
      return fail(feedbackProblem(400, FEEDBACK_ALREADY_CLAIMED, '', "You've already claimed this one."));
    }
    const now = nowUs();
    const named = this.store.reports.find(
      (report) => report.target_type === request.target_type && report.target_id === request.target_id,
    );
    const authData = this.auth.authData;
    const claimant = authData.isAuth
      ? { name: `${authData.firstName} ${authData.lastName}`.trim(), email: authData.email }
      : { name: '', email: '' };
    const claim: ClaimItem = {
      id: this.store.claimId(),
      relationship: request.relationship,
      how_to_verify: request.how_to_verify.trim(),
      status: 'pending',
      review_notes: '',
      reviewed_us: null,
      created_us: now,
      updated_us: now,
      target_type: request.target_type,
      target_id: request.target_id,
      target_name: named?.target_name || label(request.target_type, request.target_id),
      target_path: named?.target_path || '',
      person_id: personId,
      claimant_name: claimant.name,
      claimant_email: claimant.email,
      reviewed_by_person_id: null,
    };
    this.store.claims.push(claim);
    return of(claimantView(claim));
  }

  getMyClaims(): Observable<ClaimItem[]> {
    const personId = this.personId();
    if (personId === null) {
      return fail(feedbackProblem(401, '', '', 'Sign in to see the listings you manage'));
    }
    return of(
      this.store.claims
        .filter((claim) => claim.person_id === personId)
        .sort((a, b) => b.created_us - a.created_us || b.id - a.id)
        .map(claimantView),
    );
  }

  updateMyClaim(id: number, relationship: ClaimRelationship, howToVerify: string): Observable<ClaimItem> {
    const claim = this.ownClaim(id);
    if (!claim) {
      return fail(feedbackProblem(404, FEEDBACK_NOT_FOUND, '', "We couldn't find that claim."));
    }
    if (claim.status !== 'pending') {
      return fail(
        feedbackProblem(400, FEEDBACK_NOT_EDITABLE, '', "We've already decided this claim, so it can't be changed."),
      );
    }
    const refused = checkClaim(relationship, howToVerify);
    if (refused) {
      return fail(refused);
    }
    claim.relationship = relationship;
    claim.how_to_verify = howToVerify.trim();
    claim.updated_us = nowUs();
    return of(claimantView(claim));
  }

  deleteMyClaim(id: number): Observable<void> {
    const claim = this.ownClaim(id);
    if (!claim) {
      return fail(feedbackProblem(404, FEEDBACK_NOT_FOUND, '', "We couldn't find that claim."));
    }
    if (claim.status === 'rejected' || claim.status === 'revoked') {
      return fail(feedbackProblem(400, FEEDBACK_NOT_EDITABLE, '', 'A declined or ended claim stays on record.'));
    }
    this.store.claims.splice(this.store.claims.indexOf(claim), 1);
    return of(undefined);
  }

  getQueueReports(query: QueueQuery = {}): Observable<ReportItem[]> {
    const domains = this.domains();
    if (!domains) {
      return fail(feedbackProblem(403, '', '', 'Missing required permission'));
    }
    const limit = query.limit ?? 50;
    const offset = query.offset ?? 0;
    return of(
      this.store.reports
        .filter((report) => this.reaches(domains, report.target_type))
        .filter((report) => !query.status || report.status === query.status)
        .filter((report) => !query.members_only || report.from_member)
        .sort((a, b) => b.created_us - a.created_us || b.id - a.id)
        .slice(offset, offset + limit)
        .map(curatorView),
    );
  }

  resolveReport(id: number, request: ResolveRequest): Observable<FeedbackDecision> {
    const domains = this.domains();
    if (!domains) {
      return fail(feedbackProblem(403, '', '', 'Missing required permission'));
    }
    if (request.outcome !== 'resolved' && request.outcome !== 'dismissed') {
      return fail(feedbackProblem(400, FEEDBACK_BAD_VALUE, 'outcome', 'Choose resolved or dismissed.'));
    }
    if ([...request.notes].length > REVIEW_NOTES_MAX) {
      return fail(feedbackProblem(400, FEEDBACK_TOO_LONG, 'notes', 'Please keep the notes shorter.'));
    }
    const report = this.store.reports.find((each) => each.id === id);
    if (!report || !this.reaches(domains, report.target_type)) {
      return fail(feedbackProblem(404, FEEDBACK_NOT_FOUND, '', "We couldn't find that item."));
    }
    if (report.status !== 'new') {
      return fail(feedbackProblem(400, FEEDBACK_NOT_EDITABLE, '', 'This one has already been decided.'));
    }
    report.status = request.outcome;
    report.review_notes = request.notes.trim();
    report.reviewed_us = nowUs();
    report.reviewed_by_person_id = this.personId();
    report.verified_stamped =
      request.outcome === 'resolved' && request.stamp_verified && report.target_type !== 'event' && !!report.target_type;
    const reachable = report.reply_email !== '' || report.person_id !== null;
    return of({ id, status: report.status, emailed: request.notify && reachable });
  }

  addHandTip(request: HandTipRequest): Observable<ReportItem> {
    if (!this.domains()) {
      return fail(feedbackProblem(404, FEEDBACK_NOT_FOUND, '', 'Only curators can add tips.'));
    }
    if (request.source !== 'newsletter' && request.source !== 'email') {
      return fail(feedbackProblem(400, FEEDBACK_BAD_VALUE, 'source', 'Choose newsletter or email.'));
    }
    const message = request.message.trim();
    const replyEmail = request.reply_email.trim();
    if (!message) {
      return fail(feedbackProblem(400, FEEDBACK_REQUIRED, 'message', 'What was the tip?'));
    }
    if ([...message].length > this.store.value('feedback_message_max_length')) {
      return fail(feedbackProblem(400, FEEDBACK_TOO_LONG, 'message', 'Please keep the tip shorter.'));
    }
    if (replyEmail.length > REPORT_REPLY_EMAIL_MAX) {
      return fail(feedbackProblem(400, FEEDBACK_TOO_LONG, 'reply_email', 'That email address is too long.'));
    }
    if (replyEmail && !EMAIL_PATTERN.test(replyEmail)) {
      return fail(
        feedbackProblem(400, FEEDBACK_BAD_EMAIL, 'reply_email', "That doesn't look like an email address."),
      );
    }
    const now = nowUs();
    const tip: StoredReport = {
      id: this.store.reportId(),
      kind: 'tip',
      page_path: '',
      page_title: '',
      message,
      photo: '',
      effective_date_us: null,
      reply_email: replyEmail,
      from_member: false,
      from_owner: false,
      source: request.source,
      status: 'new',
      reviewed_us: null,
      verified_stamped: false,
      created_us: now,
      updated_us: now,
      target_type: '',
      target_id: null,
      target_name: '',
      target_path: '',
      review_notes: '',
      reviewed_by_person_id: null,
      person_id: null,
    };
    this.store.reports.push(tip);
    return of(curatorView(tip));
  }

  getQueueClaims(status: ClaimStatus | '' = ''): Observable<ClaimItem[]> {
    const domains = this.domains();
    if (!domains) {
      return fail(feedbackProblem(403, '', '', 'Missing required permission'));
    }
    return of(
      this.store.claims
        .filter((claim) => this.reaches(domains, claim.target_type))
        .filter((claim) => !status || claim.status === status)
        .sort((a, b) => b.created_us - a.created_us || b.id - a.id)
        .map((claim) => structuredClone(claim)),
    );
  }

  reviewClaim(id: number, decision: ClaimDecision, notes: string): Observable<FeedbackDecision> {
    const domains = this.domains();
    if (!domains) {
      return fail(feedbackProblem(403, '', '', 'Missing required permission'));
    }
    const moves: Record<ClaimDecision, { from: ClaimStatus; to: ClaimStatus }> = {
      approve: { from: 'pending', to: 'approved' },
      reject: { from: 'pending', to: 'rejected' },
      revoke: { from: 'approved', to: 'revoked' },
    };
    const move = moves[decision];
    if (!move) {
      return fail(feedbackProblem(400, FEEDBACK_BAD_VALUE, 'decision', 'Choose approve, reject, or revoke.'));
    }
    if ([...notes].length > REVIEW_NOTES_MAX) {
      return fail(feedbackProblem(400, FEEDBACK_TOO_LONG, 'notes', 'Please keep the notes shorter.'));
    }
    const claim = this.store.claims.find((each) => each.id === id);
    if (!claim || !this.reaches(domains, claim.target_type)) {
      return fail(feedbackProblem(404, FEEDBACK_NOT_FOUND, '', "We couldn't find that claim."));
    }
    if (claim.status !== move.from) {
      return fail(feedbackProblem(400, FEEDBACK_NOT_EDITABLE, '', 'This claim has already been decided.'));
    }
    claim.status = move.to;
    claim.review_notes = notes.trim();
    claim.reviewed_us = nowUs();
    claim.reviewed_by_person_id = this.personId();
    return of({ id, status: claim.status, emailed: true });
  }

  getSummary(): Observable<FeedbackSummary> {
    const domains = this.domains();
    if (!domains) {
      return fail(feedbackProblem(403, '', '', 'Missing required permission'));
    }
    return of({
      new_reports: this.store.reports.filter(
        (report) => report.status === 'new' && this.reaches(domains, report.target_type),
      ).length,
      pending_claims: this.store.claims.filter(
        (claim) => claim.status === 'pending' && this.reaches(domains, claim.target_type),
      ).length,
    });
  }

  getEmailPace(): Observable<EmailPace> {
    const personId = this.personId();
    if (personId === null || !this.domains()) {
      return fail(feedbackProblem(403, '', '', 'Missing required permission'));
    }
    return of(this.store.paces.get(personId) ?? 'hourly');
  }

  setEmailPace(pace: EmailPace): Observable<EmailPace> {
    const personId = this.personId();
    if (personId === null || !this.domains()) {
      return fail(feedbackProblem(403, '', '', 'Missing required permission'));
    }
    if (!PACES.includes(pace)) {
      return fail(feedbackProblem(400, FEEDBACK_BAD_VALUE, 'pace', 'Choose every_item, hourly, daily, or none.'));
    }
    this.store.paces.set(personId, pace);
    return of(pace);
  }

  getSettings(): Observable<FeedbackSettings> {
    if (!this.isAdmin()) {
      return fail(feedbackProblem(403, '', '', 'Missing required permission'));
    }
    return of(this.store.settings());
  }

  saveSettings(update: FeedbackSettingsUpdate): Observable<FeedbackSettings> {
    if (!this.isAdmin()) {
      return fail(feedbackProblem(403, '', '', 'Missing required permission'));
    }
    const refused = this.store.save(update);
    return refused ? fail(refused) : of(this.store.settings());
  }

  private personId(): number | null {
    const authData: AuthData = this.auth.authData;
    return authData.isAuth ? Number(authData.personId) : null;
  }

  private isAdmin(): boolean {
    const authData: AuthData = this.auth.authData;
    return authData.isAuth && authData.isAdmin;
  }

  private domains(): { events: boolean; guide: boolean } | null {
    const authData: AuthData = this.auth.authData;
    if (!authData.isAuth) return null;
    const permissions = authData.permissions ?? [];
    const events = authData.isAdmin || permissions.includes('manage_events');
    const guide = authData.isAdmin || permissions.includes('manage_guide');
    return events || guide ? { events, guide } : null;
  }

  private reaches(domains: { events: boolean; guide: boolean }, targetType: TargetType | ''): boolean {
    const needs = domainsOf(targetType);
    return (needs.events && domains.events) || (needs.guide && domains.guide);
  }

  private isOwner(personId: number, targetType: TargetType | '', targetId: number): boolean {
    return this.store.claims.some(
      (claim) =>
        claim.person_id === personId &&
        claim.status === 'approved' &&
        claim.target_type === targetType &&
        claim.target_id === targetId,
    );
  }

  private ownReport(id: number): StoredReport | undefined {
    const personId = this.personId();
    return personId === null
      ? undefined
      : this.store.reports.find((report) => report.id === id && report.person_id === personId);
  }

  private ownClaim(id: number): ClaimItem | undefined {
    const personId = this.personId();
    return personId === null
      ? undefined
      : this.store.claims.find((claim) => claim.id === id && claim.person_id === personId);
  }

  // The hourly limits (pin-down 6): a member's own count, or the visitor's
  // and the site's for signed-out reports. Offline there's one visitor.
  private withinLimits(personId: number | null, now: number): boolean {
    const since = now - HOUR_US;
    if (personId !== null) {
      const sends = (this.store.memberSendsUs.get(personId) ?? []).filter((at) => at > since);
      if (sends.length >= this.store.value('feedback_member_hourly')) return false;
      this.store.memberSendsUs.set(personId, [...sends, now]);
      return true;
    }
    const recent = this.store.signedOutSendsUs.filter((at) => at > since);
    const cap = Math.min(
      this.store.value('feedback_signed_out_visitor_hourly'),
      this.store.value('feedback_signed_out_site_hourly'),
    );
    if (recent.length >= cap) return false;
    this.store.signedOutSendsUs.splice(0, this.store.signedOutSendsUs.length, ...recent, now);
    return true;
  }
}

function checkClaim(relationship: string, howToVerify: string): FeedbackProblem | null {
  if (!relationship) {
    return feedbackProblem(400, FEEDBACK_REQUIRED, 'relationship', 'How are you connected to it?');
  }
  if (!RELATIONSHIPS.includes(relationship as ClaimRelationship)) {
    return feedbackProblem(
      400,
      FEEDBACK_BAD_VALUE,
      'relationship',
      'Choose owner, manager, organizer, staff, or other.',
    );
  }
  if ([...howToVerify.trim()].length > CLAIM_HOW_TO_VERIFY_MAX) {
    return feedbackProblem(
      400,
      FEEDBACK_TOO_LONG,
      'how_to_verify',
      `Please keep this under ${CLAIM_HOW_TO_VERIFY_MAX} characters.`,
    );
  }
  return null;
}

// The claimant's view: the curator's note, never who asked.
function claimantView(claim: ClaimItem): ClaimItem {
  const {
    person_id: _person,
    claimant_name: _name,
    claimant_email: _email,
    reviewed_by_person_id: _by,
    ...view
  } = claim;
  return structuredClone(view) as ClaimItem;
}
