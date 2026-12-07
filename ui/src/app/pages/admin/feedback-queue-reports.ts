import { Component, DestroyRef, inject, OnInit, signal } from '@angular/core';
import { takeUntilDestroyed } from '@angular/core/rxjs-interop';
import { FormControl, FormGroup, ReactiveFormsModule } from '@angular/forms';
import { RouterLink } from '@angular/router';
import { MatButtonModule } from '@angular/material/button';
import { MatButtonToggleModule } from '@angular/material/button-toggle';
import { MatCardModule } from '@angular/material/card';
import { MatCheckboxModule } from '@angular/material/checkbox';
import { MatFormFieldModule } from '@angular/material/form-field';
import { MatInputModule } from '@angular/material/input';
import { MatProgressSpinnerModule } from '@angular/material/progress-spinner';
import { MatRadioModule } from '@angular/material/radio';
import { MatSlideToggleModule } from '@angular/material/slide-toggle';
import { ToastService } from '@honuware/ui/foundation';
import {
  FEEDBACK_ACCESS,
  HandTipRequest,
  ReportItem,
  ReportKind,
  ReportOutcome,
  ReportStatus,
  REVIEW_NOTES_MAX,
  toFeedbackProblem,
} from '../../core/feedback-access/feedback-access';
import {
  reportKindLabel,
  REPORT_STATUS_LABELS,
  TARGET_TYPE_LABELS,
} from '../../core/feedback-access/feedback-labels';
import { formatEventShortDate } from '../../core/utils/events-date.utils';

const PAGE_SIZE = 50;

// The decision panel open on one row.
interface Deciding {
  id: number;
  outcome: ReportOutcome;
}

// The status filter: one status, or '' for all.
export type QueueStatusFilter = ReportStatus | '';

// /admin/feedback › Reports & tips (CM1 §5.6, pin-downs 9 and 10). The server
// lists only what the caller's permissions can act on, newest first; the page
// shows what it's given. Filter by status and "Members only". Each row shows
// its kind, the listing (linking to its public page), the message, who it's
// from, and the reply address (curators only). Resolve or Dismiss opens the
// notes box with its two ticks: "I checked the facts" (resolving only, and
// only for a listing with a verified date) and "Let them know". "Add a tip"
// records one that came by newsletter or email (OQ10). A photo-removal row
// names the photo and links to where it's taken down.
@Component({
  selector: 'app-feedback-queue-reports',
  imports: [
    ReactiveFormsModule,
    RouterLink,
    MatButtonModule,
    MatButtonToggleModule,
    MatCardModule,
    MatCheckboxModule,
    MatFormFieldModule,
    MatInputModule,
    MatProgressSpinnerModule,
    MatRadioModule,
    MatSlideToggleModule,
  ],
  templateUrl: './feedback-queue-reports.html',
  styleUrl: './admin-feedback.scss',
})
export class FeedbackQueueReports implements OnInit {
  private access = inject(FEEDBACK_ACCESS);
  private toast = inject(ToastService);
  private destroyRef = inject(DestroyRef);

  readonly status = signal<QueueStatusFilter>('new');
  readonly membersOnly = signal(false);
  readonly loading = signal(true);
  readonly failed = signal(false);
  readonly reports = signal<ReportItem[]>([]);
  readonly more = signal(false);
  readonly deciding = signal<Deciding | null>(null);
  readonly busy = signal(false);
  readonly decideError = signal('');
  readonly addingTip = signal(false);
  readonly tipError = signal<{ field: string; message: string } | null>(null);

  readonly decideForm = new FormGroup({
    notes: new FormControl('', { nonNullable: true }),
    stampVerified: new FormControl(false, { nonNullable: true }),
    notify: new FormControl(false, { nonNullable: true }),
  });

  readonly tipForm = new FormGroup({
    source: new FormControl<'newsletter' | 'email'>('newsletter', { nonNullable: true }),
    message: new FormControl('', { nonNullable: true }),
    replyEmail: new FormControl('', { nonNullable: true }),
  });

  get notesMax(): number {
    return REVIEW_NOTES_MAX;
  }

  ngOnInit(): void {
    this.load();
  }

  setStatus(status: QueueStatusFilter): void {
    this.status.set(status);
    this.load();
  }

  setMembersOnly(membersOnly: boolean): void {
    this.membersOnly.set(membersOnly);
    this.load();
  }

  load(append = false): void {
    const offset = append ? this.reports().length : 0;
    if (!append) {
      this.loading.set(true);
    }
    this.failed.set(false);
    this.access
      .getQueueReports({
        status: this.status(),
        members_only: this.membersOnly(),
        limit: PAGE_SIZE,
        offset,
      })
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: (reports) => {
          this.reports.set(append ? [...this.reports(), ...reports] : reports);
          this.more.set(reports.length === PAGE_SIZE);
          this.loading.set(false);
        },
        error: () => {
          this.failed.set(true);
          this.loading.set(false);
        },
      });
  }

  // --- How a row reads ---

  title(report: ReportItem): string {
    if (report.kind === 'tip') return 'A tip';
    return report.target_name || `${report.page_title} (removed)`;
  }

  kindLabel(report: ReportItem): string {
    return reportKindLabel(report.kind, report.target_type);
  }

  statusLabel(report: ReportItem): string {
    return REPORT_STATUS_LABELS[report.status];
  }

  typeLabel(report: ReportItem): string {
    return report.target_type ? TARGET_TYPE_LABELS[report.target_type] : '';
  }

  from(report: ReportItem): string {
    if (report.from_owner) return "From the listing's owner";
    if (report.source === 'newsletter') return 'From the newsletter';
    if (report.source === 'email') return 'By email';
    return report.from_member ? 'From a member' : '';
  }

  sentOn(report: ReportItem): string {
    return formatEventShortDate(report.created_us);
  }

  since(report: ReportItem): string {
    return report.effective_date_us ? formatEventShortDate(report.effective_date_us) : '';
  }

  decidedOn(report: ReportItem): string {
    return report.reviewed_us ? formatEventShortDate(report.reviewed_us) : '';
  }

  // Where a photo is taken down, as the curators' email says: an event's
  // gallery is in the event editor; a series' is in the series editor (AD1:
  // not Manage Data, which is a developer's tool).
  photoEditorLink(
    report: ReportItem,
  ): { path: string; query: Record<string, number> | null; label: string } | null {
    if (report.kind !== 'photo_removal' || report.target_id === null) return null;
    if (report.target_type === 'event') {
      return {
        path: '/admin/events',
        query: { edit: report.target_id },
        label: 'the event editor',
      };
    }
    if (report.target_type === 'series') {
      return {
        path: `/admin/edit/series/${report.target_id}`,
        query: null,
        label: 'the series editor',
      };
    }
    return null;
  }

  // "I checked the facts" goes only on a listing that keeps a verified date:
  // anything but an event or a tip.
  canStamp(report: ReportItem): boolean {
    return report.target_type !== '' && report.target_type !== 'event';
  }

  // Someone to tell: the server says (an address given, or the account's
  // confirmed one). Not just "from a member": a member's report about a
  // health listing isn't tied to them (found in the 12/5 live walkthrough).
  canNotify(report: ReportItem): boolean {
    return report.can_notify === true;
  }

  // --- Deciding ---

  startDeciding(report: ReportItem, outcome: ReportOutcome): void {
    this.decideForm.reset({ notes: '', stampVerified: false, notify: this.canNotify(report) });
    this.decideError.set('');
    this.addingTip.set(false);
    this.deciding.set({ id: report.id, outcome });
  }

  cancelDeciding(): void {
    this.deciding.set(null);
  }

  decide(report: ReportItem): void {
    const deciding = this.deciding();
    if (!deciding || this.busy()) {
      return;
    }
    const value = this.decideForm.getRawValue();
    const notes = value.notes.trim();
    if ([...notes].length > REVIEW_NOTES_MAX) {
      this.decideError.set('Please keep the notes shorter.');
      return;
    }
    const stampVerified =
      deciding.outcome === 'resolved' && this.canStamp(report) && value.stampVerified;
    const notify = this.canNotify(report) && value.notify;
    this.busy.set(true);
    this.access
      .resolveReport(report.id, {
        outcome: deciding.outcome,
        notes,
        stamp_verified: stampVerified,
        notify,
      })
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: (decision) => {
          this.busy.set(false);
          this.deciding.set(null);
          this.reports.update((reports) =>
            reports.map((each) =>
              each.id === report.id
                ? {
                    ...each,
                    status: decision.status as ReportStatus,
                    review_notes: notes,
                    reviewed_us: Date.now() * 1000,
                    verified_stamped: stampVerified,
                  }
                : each,
            ),
          );
          const done = deciding.outcome === 'resolved' ? 'Resolved.' : 'Dismissed.';
          this.toast.success(
            notify && !decision.emailed
              ? `${done} The email to them didn't go; an admin alert says why.`
              : notify
                ? `${done} We let them know.`
                : done,
          );
        },
        error: (error: unknown) => {
          this.busy.set(false);
          this.decideError.set(toFeedbackProblem(error).detail);
        },
      });
  }

  // --- A tip by hand ---

  startTip(): void {
    this.tipForm.reset({ source: 'newsletter', message: '', replyEmail: '' });
    this.tipError.set(null);
    this.deciding.set(null);
    this.addingTip.set(true);
  }

  cancelTip(): void {
    this.addingTip.set(false);
  }

  tipErrorFor(field: string): string {
    const problem = this.tipError();
    return problem?.field === field ? problem.message : '';
  }

  addTip(): void {
    if (this.busy()) {
      return;
    }
    const value = this.tipForm.getRawValue();
    const request: HandTipRequest = {
      source: value.source,
      message: value.message.trim(),
      reply_email: value.replyEmail.trim(),
    };
    if (!request.message) {
      this.tipError.set({ field: 'message', message: 'What was the tip?' });
      return;
    }
    this.busy.set(true);
    this.access
      .addHandTip(request)
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: (tip) => {
          this.busy.set(false);
          this.addingTip.set(false);
          if (
            this.status() !== 'resolved' &&
            this.status() !== 'dismissed' &&
            !this.membersOnly()
          ) {
            this.reports.update((reports) => [tip, ...reports]);
          }
          this.toast.success('Tip added.');
        },
        error: (error: unknown) => {
          this.busy.set(false);
          const problem = toFeedbackProblem(error);
          this.tipError.set({ field: problem.field || 'message', message: problem.detail });
        },
      });
  }
}
