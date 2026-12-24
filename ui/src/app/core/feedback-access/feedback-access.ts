import { HttpErrorResponse } from '@angular/common/http';
import { InjectionToken } from '@angular/core';
import { Observable } from 'rxjs';

// CM1 — feedback loops: reports and tips, "this is mine" claims, the
// curators' queue and its settings. Field names mirror the wire (snake_case).
// Times are `_us` UTC instants.

// What a report or claim is about. A tip has none.
export type TargetType =
  | 'venue'
  | 'organization'
  | 'place'
  | 'service_listing'
  | 'guide_page'
  | 'series'
  | 'event';

// The listings a member can claim (CM1 OQ5).
export type ClaimableTargetType = 'venue' | 'organization' | 'service_listing' | 'series';

// The public form's four; a tip; an owner's two (an approved claim only); and
// CM3's photo-removal requests, which only ever come through that form.
export type ReportKind =
  | 'closed'
  | 'moved'
  | 'out_of_date'
  | 'new_info'
  | 'tip'
  | 'owner_update'
  | 'owner_confirmed'
  | 'photo_removal';

export const REPORT_KINDS: readonly ReportKind[] = ['closed', 'moved', 'out_of_date', 'new_info'];
export const OWNER_KINDS: readonly ReportKind[] = ['owner_update', 'owner_confirmed'];

// "Since when?" goes with these two only.
export function kindTakesDate(kind: ReportKind | ''): boolean {
  return kind === 'closed' || kind === 'moved';
}

// The form asks "Since when?" except about an event: it's one date, so it's
// cancelled, not closed since a day (found in the 12/5 live walkthrough).
export function reportTakesDate(kind: ReportKind | '', targetType: TargetType | '' | null): boolean {
  return kindTakesDate(kind) && targetType !== 'event';
}

export type ReportStatus = 'new' | 'resolved' | 'dismissed';
export type ReportSource = 'site' | 'newsletter' | 'email';
export type ClaimStatus = 'pending' | 'approved' | 'rejected' | 'revoked';
export type ClaimRelationship = 'owner' | 'manager' | 'organizer' | 'staff' | 'other';
export type ClaimDecision = 'approve' | 'reject' | 'revoke';
export type ReportOutcome = 'resolved' | 'dismissed';
export type EmailPace = 'every_item' | 'hourly' | 'daily' | 'none';

// The server's fixed limits (report_helper.h, claim_helper.h,
// feedback_queue_helper.h). The message limit is a setting: read it from the
// policy.
export const REPORT_PAGE_PATH_MAX = 300;
export const REPORT_PAGE_TITLE_MAX = 200;
export const REPORT_REPLY_EMAIL_MAX = 254;
export const CLAIM_HOW_TO_VERIFY_MAX = 1000;
export const REVIEW_NOTES_MAX = 5000;

// The refusals a page may need to tell apart.
export const FEEDBACK_REQUIRED = 'REQUIRED';
export const FEEDBACK_TOO_LONG = 'TOO_LONG';
export const FEEDBACK_BAD_PAGE = 'BAD_PAGE';
export const FEEDBACK_BAD_EMAIL = 'BAD_EMAIL';
export const FEEDBACK_RATE_LIMITED = 'RATE_LIMITED';
export const FEEDBACK_BAD_KIND = 'BAD_KIND';
export const FEEDBACK_BAD_TARGET = 'BAD_TARGET';
export const FEEDBACK_BAD_DATE = 'BAD_DATE';
export const FEEDBACK_BAD_VALUE = 'BAD_VALUE';
export const FEEDBACK_NOT_OWNER = 'NOT_OWNER';
export const FEEDBACK_NOT_EDITABLE = 'NOT_EDITABLE';
export const FEEDBACK_SIGN_IN_REQUIRED = 'SIGN_IN_REQUIRED';
export const FEEDBACK_EMAIL_NOT_CONFIRMED = 'EMAIL_NOT_CONFIRMED';
export const FEEDBACK_ALREADY_CLAIMED = 'ALREADY_CLAIMED';
export const FEEDBACK_NOT_FOUND = 'NOT_FOUND';

// POST /api/listing_reports (and /mine). A tip leaves the target out.
// `website` is the honeypot: always '' from a person.
export interface ReportRequest {
  kind: ReportKind;
  target_type?: TargetType;
  target_id?: number;
  page_path: string;
  page_title: string;
  message: string;
  effective_date_us?: number;
  reply_email: string;
  website: string;
}

// What sending a report answers: whether it went with the sender's account,
// so it's under "Your contributions". Never when sent signed out, and never
// for a health listing (pin-down 11).
export interface SentReport {
  kept_with_account: boolean;
}

// GET /api/listing_reports/policy: what the form needs before it's shown.
export interface ReportPolicy {
  accepts_signed_out: boolean;
  message_max_length: number;
}

// A report or tip. The sender's own view has no review fields; the curators'
// view adds `review_notes` and `reviewed_by_person_id`.
export interface ReportItem {
  id: number;
  kind: ReportKind;
  page_path: string;
  page_title: string;
  message: string;
  photo: string;
  effective_date_us: number | null;
  reply_email: string;
  from_member: boolean;
  from_owner: boolean;
  source: ReportSource;
  status: ReportStatus;
  reviewed_us: number | null;
  verified_stamped: boolean;
  created_us: number;
  updated_us: number;
  // '' and null for a tip.
  target_type: TargetType | '';
  target_id: number | null;
  // '' when the listing is gone.
  target_name: string;
  // Its public page, site-relative ("/guide/orgs/rain-city-league").
  target_path: string;
  review_notes?: string;
  reviewed_by_person_id?: number | null;
  // The curators' view: whether "Let them know" has someone to tell (an
  // address they gave, or their account's confirmed one). A member's report
  // about a health listing has neither.
  can_notify?: boolean;
}

// PATCH /api/listing_reports/<id>: the sender's edit while it's new. The kind
// may change within its group (the four report kinds, or the owner's two).
export interface ReportEdit {
  kind?: ReportKind;
  message: string;
  effective_date_us?: number;
  reply_email?: string;
}

// POST /api/listing_claims.
export interface ClaimRequest {
  target_type: ClaimableTargetType;
  target_id: number;
  relationship: ClaimRelationship;
  how_to_verify: string;
}

// A claim. The claimant sees the curator's note (what they checked); the
// curators' view adds who asked.
export interface ClaimItem {
  id: number;
  relationship: ClaimRelationship;
  how_to_verify: string;
  status: ClaimStatus;
  review_notes: string;
  reviewed_us: number | null;
  created_us: number;
  updated_us: number;
  target_type: ClaimableTargetType;
  target_id: number;
  target_name: string;
  target_path: string;
  // The listing is still there, but isn't public right now, so its name and
  // path are ''. Without it, an empty name means the listing was removed.
  target_withheld?: boolean;
  person_id?: number;
  claimant_name?: string;
  claimant_email?: string;
  reviewed_by_person_id?: number | null;
}

// GET /api/admin/feedback/reports. `status` '' is all; `limit` 1 to 200 (50).
export interface QueueQuery {
  status?: ReportStatus | '';
  members_only?: boolean;
  limit?: number;
  offset?: number;
}

// POST /api/admin/feedback/reports/<id>/resolve. `stamp_verified` is "I
// checked the facts: mark the listing verified today" (never on a dismissal);
// `notify` is "Let them know".
export interface ResolveRequest {
  outcome: ReportOutcome;
  notes: string;
  stamp_verified: boolean;
  notify: boolean;
}

// What a decision did. `emailed` is false when there was no one to tell, or
// the email failed (an admin alert says which).
export interface FeedbackDecision {
  id: number;
  status: ReportStatus | ClaimStatus;
  emailed: boolean;
}

// POST /api/admin/feedback/reports: a tip a curator adds by hand (CM1 OQ10).
export interface HandTipRequest {
  source: 'newsletter' | 'email';
  message: string;
  reply_email: string;
}

// GET /api/admin/feedback/summary: what's waiting in the caller's domains.
export interface FeedbackSummary {
  new_reports: number;
  pending_claims: number;
}

export interface FeedbackNumberSetting {
  value: number;
  default: number;
  min: number;
  max: number;
}

// GET /api/admin/feedback/settings (admin_portal), each under its config key.
export interface FeedbackSettings {
  feedback_keep_days: FeedbackNumberSetting;
  feedback_accept_signed_out: { value: boolean; default: boolean };
  feedback_message_max_length: FeedbackNumberSetting;
  feedback_signed_out_visitor_hourly: FeedbackNumberSetting;
  feedback_signed_out_site_hourly: FeedbackNumberSetting;
  feedback_member_hourly: FeedbackNumberSetting;
}

// PATCH /api/admin/feedback/settings: any of them, as plain values. Out of
// range is a 400 naming the field (…_OUT_OF_RANGE), and nothing is saved.
export interface FeedbackSettingsUpdate {
  feedback_keep_days?: number;
  feedback_accept_signed_out?: boolean;
  feedback_message_max_length?: number;
  feedback_signed_out_visitor_hourly?: number;
  feedback_signed_out_site_hourly?: number;
  feedback_member_hourly?: number;
}

export type FeedbackNumberSettingKey =
  | 'feedback_keep_days'
  | 'feedback_message_max_length'
  | 'feedback_signed_out_visitor_hourly'
  | 'feedback_signed_out_site_hourly'
  | 'feedback_member_hourly';

// A refusal, read from the server's problem body: `error_code` names it,
// `field` is the JSON field it's about, `detail` the message to show.
export interface FeedbackProblem {
  status: number;
  error_code: string;
  field: string;
  detail: string;
}

const FALLBACK_DETAIL = 'Something went wrong. Please try again in a moment.';

// Any error from these routes → a FeedbackProblem. A problem passes through as
// it is, so the mock can throw one directly.
export function toFeedbackProblem(error: unknown): FeedbackProblem {
  if (isFeedbackProblem(error)) {
    return error;
  }
  const status = error instanceof HttpErrorResponse ? error.status : 0;
  const body = error instanceof HttpErrorResponse ? error.error : null;
  const raw = body !== null && typeof body === 'object' ? (body as Record<string, unknown>) : {};
  return {
    status,
    error_code: typeof raw['error_code'] === 'string' ? raw['error_code'] : '',
    field: typeof raw['field'] === 'string' ? raw['field'] : '',
    detail: typeof raw['detail'] === 'string' && raw['detail'] ? raw['detail'] : FALLBACK_DETAIL,
  };
}

export function feedbackProblem(
  status: number,
  errorCode: string,
  field: string,
  detail: string,
): FeedbackProblem {
  return { status, error_code: errorCode, field, detail };
}

function isFeedbackProblem(error: unknown): error is FeedbackProblem {
  return (
    error !== null &&
    typeof error === 'object' &&
    'error_code' in error &&
    'detail' in error &&
    !(error instanceof HttpErrorResponse)
  );
}

// Every call errors with a FeedbackProblem, never a raw HTTP error.
export interface FeedbackAccess {
  // --- Anyone ---
  // GET /api/listing_reports/policy.
  getPolicy(): Observable<ReportPolicy>;
  // POST /api/listing_reports/mine when `asMember` (it's tied to the account
  // and listed under "Your contributions"), else POST /api/listing_reports
  // (sent as no one, the only way for a signed-out visitor). The honeypot's
  // answer is the same success.
  sendReport(request: ReportRequest, asMember: boolean): Observable<SentReport>;

  // --- A signed-in member ---
  // GET /api/listing_reports/mine — newest first.
  getMyReports(): Observable<ReportItem[]>;
  // PATCH /api/listing_reports/<id> — while new.
  updateMyReport(id: number, edit: ReportEdit): Observable<ReportItem>;
  // DELETE /api/listing_reports/<id> — while new.
  deleteMyReport(id: number): Observable<void>;
  // POST /api/listing_claims — a confirmed email; one live claim per listing.
  claim(request: ClaimRequest): Observable<ClaimItem>;
  // GET /api/listing_claims/mine — newest first.
  getMyClaims(): Observable<ClaimItem[]>;
  // PATCH /api/listing_claims/<id> — while pending.
  updateMyClaim(id: number, relationship: ClaimRelationship, howToVerify: string): Observable<ClaimItem>;
  // DELETE /api/listing_claims/<id> — withdraw a pending claim, or stop
  // managing an approved one.
  deleteMyClaim(id: number): Observable<void>;

  // --- A curator (manage_events or manage_guide), in their own domains ---
  getQueueReports(query?: QueueQuery): Observable<ReportItem[]>;
  resolveReport(id: number, request: ResolveRequest): Observable<FeedbackDecision>;
  addHandTip(request: HandTipRequest): Observable<ReportItem>;
  // `status` '' is all.
  getQueueClaims(status?: ClaimStatus | ''): Observable<ClaimItem[]>;
  reviewClaim(id: number, decision: ClaimDecision, notes: string): Observable<FeedbackDecision>;
  getSummary(): Observable<FeedbackSummary>;
  // The caller's own email pace; hourly until they choose.
  getEmailPace(): Observable<EmailPace>;
  setEmailPace(pace: EmailPace): Observable<EmailPace>;

  // --- An admin (admin_portal) ---
  getSettings(): Observable<FeedbackSettings>;
  saveSettings(update: FeedbackSettingsUpdate): Observable<FeedbackSettings>;
}

export const FEEDBACK_ACCESS = new InjectionToken<FeedbackAccess>('FEEDBACK_ACCESS');
