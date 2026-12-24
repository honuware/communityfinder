import { HttpClient } from '@angular/common/http';
import { inject, Injectable } from '@angular/core';
import { catchError, map, Observable, throwError } from 'rxjs';
import { HONUWARE_API_BASE } from '@honuware/ui/access';
import {
  ClaimDecision,
  ClaimItem,
  ClaimRelationship,
  ClaimRequest,
  ClaimStatus,
  ClaimableTargetType,
  EmailPace,
  FeedbackAccess,
  FeedbackDecision,
  FeedbackNumberSetting,
  FeedbackSettings,
  FeedbackSettingsUpdate,
  FeedbackSummary,
  HandTipRequest,
  QueueQuery,
  ReportEdit,
  ReportItem,
  ReportKind,
  ReportPolicy,
  ReportRequest,
  SentReport,
  ReportSource,
  ReportStatus,
  ResolveRequest,
  TargetType,
  toFeedbackProblem,
} from './feedback-access';

// The real HTTP implementation. `withCredentials` carries the session cookie;
// the CsrfInterceptor stamps the X-CSRF-Token header on the state-changing
// calls. The public POST /api/listing_reports is let through the server's CSRF
// guard without one, for a visitor who never signed in. Errors come back as
// FeedbackProblems; replies go through normalize*, so pages get typed values.
@Injectable()
export class FeedbackHttpAccess implements FeedbackAccess {
  private http = inject(HttpClient);
  private apiBase = inject(HONUWARE_API_BASE);

  getPolicy(): Observable<ReportPolicy> {
    return this.get('/listing_reports/policy').pipe(map(normalizePolicy));
  }

  sendReport(request: ReportRequest, asMember: boolean): Observable<SentReport> {
    const path = asMember ? '/listing_reports/mine' : '/listing_reports';
    return this.http
      .post<unknown>(`${this.apiBase}${path}`, request, { withCredentials: true })
      .pipe(
        map((reply) => ({
          kept_with_account: (reply as { kept_with_account?: unknown } | null)?.kept_with_account === true,
        })),
        catchError((error) => throwError(() => toFeedbackProblem(error))),
      );
  }

  getMyReports(): Observable<ReportItem[]> {
    return this.get('/listing_reports/mine').pipe(map((reply) => itemsOf(reply).map(normalizeReport)));
  }

  updateMyReport(id: number, edit: ReportEdit): Observable<ReportItem> {
    return this.http
      .patch<unknown>(`${this.apiBase}/listing_reports/${id}`, edit, { withCredentials: true })
      .pipe(
        map(normalizeReport),
        catchError((error) => throwError(() => toFeedbackProblem(error))),
      );
  }

  deleteMyReport(id: number): Observable<void> {
    return this.delete(`/listing_reports/${id}`);
  }

  claim(request: ClaimRequest): Observable<ClaimItem> {
    return this.post('/listing_claims', request).pipe(map(normalizeClaim));
  }

  getMyClaims(): Observable<ClaimItem[]> {
    return this.get('/listing_claims/mine').pipe(map((reply) => itemsOf(reply).map(normalizeClaim)));
  }

  updateMyClaim(id: number, relationship: ClaimRelationship, howToVerify: string): Observable<ClaimItem> {
    return this.http
      .patch<unknown>(
        `${this.apiBase}/listing_claims/${id}`,
        { relationship, how_to_verify: howToVerify },
        { withCredentials: true },
      )
      .pipe(
        map(normalizeClaim),
        catchError((error) => throwError(() => toFeedbackProblem(error))),
      );
  }

  deleteMyClaim(id: number): Observable<void> {
    return this.delete(`/listing_claims/${id}`);
  }

  getQueueReports(query: QueueQuery = {}): Observable<ReportItem[]> {
    return this.get(`/admin/feedback/reports${queueQueryString(query)}`).pipe(
      map((reply) => itemsOf(reply).map(normalizeReport)),
    );
  }

  resolveReport(id: number, request: ResolveRequest): Observable<FeedbackDecision> {
    return this.post(`/admin/feedback/reports/${id}/resolve`, request).pipe(map(normalizeDecision));
  }

  addHandTip(request: HandTipRequest): Observable<ReportItem> {
    return this.post('/admin/feedback/reports', request).pipe(map(normalizeReport));
  }

  getQueueClaims(status: ClaimStatus | '' = ''): Observable<ClaimItem[]> {
    const query = status ? `?status=${encodeURIComponent(status)}` : '';
    return this.get(`/admin/feedback/claims${query}`).pipe(map((reply) => itemsOf(reply).map(normalizeClaim)));
  }

  reviewClaim(id: number, decision: ClaimDecision, notes: string): Observable<FeedbackDecision> {
    return this.post(`/admin/feedback/claims/${id}/review`, { decision, notes }).pipe(map(normalizeDecision));
  }

  getSummary(): Observable<FeedbackSummary> {
    return this.get('/admin/feedback/summary').pipe(
      map((reply) => {
        const raw = asRaw(reply);
        return {
          new_reports: Number(raw['new_reports']) || 0,
          pending_claims: Number(raw['pending_claims']) || 0,
        };
      }),
    );
  }

  getEmailPace(): Observable<EmailPace> {
    return this.get('/admin/feedback/email_pace').pipe(map(paceOf));
  }

  setEmailPace(pace: EmailPace): Observable<EmailPace> {
    return this.http
      .put<unknown>(`${this.apiBase}/admin/feedback/email_pace`, { pace }, { withCredentials: true })
      .pipe(
        map(paceOf),
        catchError((error) => throwError(() => toFeedbackProblem(error))),
      );
  }

  getSettings(): Observable<FeedbackSettings> {
    return this.get('/admin/feedback/settings').pipe(map(normalizeFeedbackSettings));
  }

  saveSettings(update: FeedbackSettingsUpdate): Observable<FeedbackSettings> {
    return this.http
      .patch<unknown>(`${this.apiBase}/admin/feedback/settings`, update, { withCredentials: true })
      .pipe(
        map(normalizeFeedbackSettings),
        catchError((error) => throwError(() => toFeedbackProblem(error))),
      );
  }

  private get(path: string): Observable<unknown> {
    return this.http
      .get<unknown>(`${this.apiBase}${path}`, { withCredentials: true })
      .pipe(catchError((error) => throwError(() => toFeedbackProblem(error))));
  }

  private post(path: string, body: unknown): Observable<unknown> {
    return this.http
      .post<unknown>(`${this.apiBase}${path}`, body, { withCredentials: true })
      .pipe(catchError((error) => throwError(() => toFeedbackProblem(error))));
  }

  private delete(path: string): Observable<void> {
    return this.http.delete<unknown>(`${this.apiBase}${path}`, { withCredentials: true }).pipe(
      map(() => undefined),
      catchError((error) => throwError(() => toFeedbackProblem(error))),
    );
  }
}

type Raw = Record<string, unknown>;

function asRaw(value: unknown): Raw {
  return value !== null && typeof value === 'object' ? (value as Raw) : {};
}

function toText(value: unknown): string {
  return value === null || value === undefined ? '' : String(value);
}

function toNumberOrNull(value: unknown): number | null {
  return value === null || value === undefined || value === '' ? null : Number(value);
}

function itemsOf(reply: unknown): unknown[] {
  const items = asRaw(reply)['items'];
  return Array.isArray(items) ? items : [];
}

function paceOf(reply: unknown): EmailPace {
  return (toText(asRaw(reply)['pace']) || 'hourly') as EmailPace;
}

export function queueQueryString(query: QueueQuery): string {
  const parts: string[] = [];
  if (query.status) parts.push(`status=${encodeURIComponent(query.status)}`);
  if (query.members_only) parts.push('members_only=true');
  if (query.limit !== undefined) parts.push(`limit=${query.limit}`);
  if (query.offset !== undefined) parts.push(`offset=${query.offset}`);
  return parts.length ? `?${parts.join('&')}` : '';
}

export function normalizePolicy(value: unknown): ReportPolicy {
  const raw = asRaw(value);
  return {
    accepts_signed_out: raw['accepts_signed_out'] !== false,
    message_max_length: Number(raw['message_max_length']) || 2000,
  };
}

export function normalizeReport(value: unknown): ReportItem {
  const raw = asRaw(value);
  const item: ReportItem = {
    id: Number(raw['id']) || 0,
    kind: toText(raw['kind']) as ReportKind,
    page_path: toText(raw['page_path']),
    page_title: toText(raw['page_title']),
    message: toText(raw['message']),
    photo: toText(raw['photo']),
    effective_date_us: toNumberOrNull(raw['effective_date_us']),
    reply_email: toText(raw['reply_email']),
    from_member: raw['from_member'] === true,
    from_owner: raw['from_owner'] === true,
    source: (toText(raw['source']) || 'site') as ReportSource,
    status: (toText(raw['status']) || 'new') as ReportStatus,
    reviewed_us: toNumberOrNull(raw['reviewed_us']),
    verified_stamped: raw['verified_stamped'] === true,
    created_us: Number(raw['created_us']) || 0,
    updated_us: Number(raw['updated_us']) || 0,
    target_type: toText(raw['target_type']) as TargetType | '',
    target_id: toNumberOrNull(raw['target_id']),
    target_name: toText(raw['target_name']),
    target_path: toText(raw['target_path']),
  };
  if ('review_notes' in raw) {
    item.review_notes = toText(raw['review_notes']);
    item.reviewed_by_person_id = toNumberOrNull(raw['reviewed_by_person_id']);
    item.can_notify = raw['can_notify'] === true;
  }
  return item;
}

export function normalizeClaim(value: unknown): ClaimItem {
  const raw = asRaw(value);
  const item: ClaimItem = {
    id: Number(raw['id']) || 0,
    relationship: (toText(raw['relationship']) || 'other') as ClaimRelationship,
    how_to_verify: toText(raw['how_to_verify']),
    status: (toText(raw['status']) || 'pending') as ClaimStatus,
    review_notes: toText(raw['review_notes']),
    reviewed_us: toNumberOrNull(raw['reviewed_us']),
    created_us: Number(raw['created_us']) || 0,
    updated_us: Number(raw['updated_us']) || 0,
    target_type: toText(raw['target_type']) as ClaimableTargetType,
    target_id: Number(raw['target_id']) || 0,
    target_name: toText(raw['target_name']),
    target_path: toText(raw['target_path']),
  };
  if (raw['target_withheld'] === true) {
    item.target_withheld = true;
  }
  if ('claimant_email' in raw) {
    item.person_id = Number(raw['person_id']) || 0;
    item.claimant_name = toText(raw['claimant_name']);
    item.claimant_email = toText(raw['claimant_email']);
    item.reviewed_by_person_id = toNumberOrNull(raw['reviewed_by_person_id']);
  }
  return item;
}

function normalizeDecision(value: unknown): FeedbackDecision {
  const raw = asRaw(value);
  return {
    id: Number(raw['id']) || 0,
    status: toText(raw['status']) as ReportStatus | ClaimStatus,
    emailed: raw['emailed'] === true,
  };
}

function numberSetting(value: unknown): FeedbackNumberSetting {
  const raw = asRaw(value);
  return {
    value: Number(raw['value']) || 0,
    default: Number(raw['default']) || 0,
    min: Number(raw['min']) || 0,
    max: Number(raw['max']) || 0,
  };
}

export function normalizeFeedbackSettings(value: unknown): FeedbackSettings {
  const raw = asRaw(value);
  const signedOut = asRaw(raw['feedback_accept_signed_out']);
  return {
    feedback_keep_days: numberSetting(raw['feedback_keep_days']),
    feedback_accept_signed_out: {
      value: signedOut['value'] !== false,
      default: signedOut['default'] !== false,
    },
    feedback_message_max_length: numberSetting(raw['feedback_message_max_length']),
    feedback_signed_out_visitor_hourly: numberSetting(raw['feedback_signed_out_visitor_hourly']),
    feedback_signed_out_site_hourly: numberSetting(raw['feedback_signed_out_site_hourly']),
    feedback_member_hourly: numberSetting(raw['feedback_member_hourly']),
  };
}
