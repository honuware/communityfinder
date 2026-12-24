import { Component, DestroyRef, inject, OnInit, signal } from '@angular/core';
import { takeUntilDestroyed } from '@angular/core/rxjs-interop';
import { FormControl, FormGroup, ReactiveFormsModule } from '@angular/forms';
import { RouterLink } from '@angular/router';
import { MatButtonModule } from '@angular/material/button';
import { MatCardModule } from '@angular/material/card';
import { MatCheckboxModule } from '@angular/material/checkbox';
import { MatFormFieldModule } from '@angular/material/form-field';
import { MatInputModule } from '@angular/material/input';
import { MatProgressSpinnerModule } from '@angular/material/progress-spinner';
import { MatRadioModule } from '@angular/material/radio';
import { MatSelectModule } from '@angular/material/select';
import { ToastService } from '@honuware/ui/foundation';
import { COMMUNITY_ACCESS } from '../../core/community-access/community-access';
import {
  CLAIM_HOW_TO_VERIFY_MAX,
  ClaimItem,
  ClaimRelationship,
  FEEDBACK_ACCESS,
  ReportRequest,
  toFeedbackProblem,
} from '../../core/feedback-access/feedback-access';
import {
  CLAIM_CHECKS,
  CLAIM_STATUS_LABELS,
  howToVerifyText,
  readHowToVerify,
  RELATIONSHIP_LABELS,
  RELATIONSHIPS,
  TARGET_TYPE_LABELS,
} from '../../core/feedback-access/feedback-labels';
import { eventPagePath } from '../../core/utils/event-links';
import { formatEventShortDate, formatEventTime } from '../../core/utils/events-date.utils';

const SERIES_PATH_PREFIX = '/events/series/';

// One of a series' upcoming dates, for an update about that date alone.
interface SeriesDate {
  id: number;
  label: string;
  title: string;
}

// "Your contributions" › Listings you manage (CM1 §5.5, pin-down 8).
// - A pending claim can be changed or withdrawn.
// - An approved one can send an update ("our hours changed"), say
//   "Everything's still right", or stop being managed. A series' update can be
//   about one of its upcoming dates ("this Friday is cancelled").
// - A declined or ended one stays, with the curator's note.
// Every update is marked "from the listing's owner" in the queue, and still
// changes nothing by itself.
@Component({
  selector: 'app-my-listings',
  imports: [
    ReactiveFormsModule,
    RouterLink,
    MatButtonModule,
    MatCardModule,
    MatCheckboxModule,
    MatFormFieldModule,
    MatInputModule,
    MatProgressSpinnerModule,
    MatRadioModule,
    MatSelectModule,
  ],
  templateUrl: './my-listings.html',
  styleUrl: './contributions.scss',
})
export class MyListings implements OnInit {
  private access = inject(FEEDBACK_ACCESS);
  private community = inject(COMMUNITY_ACCESS);
  private toast = inject(ToastService);
  private destroyRef = inject(DestroyRef);

  readonly loading = signal(true);
  readonly failed = signal(false);
  readonly claims = signal<ClaimItem[]>([]);
  // One panel open at a time, tab-wide.
  readonly editingId = signal<number | null>(null);
  readonly updatingId = signal<number | null>(null);
  readonly confirmingId = signal<number | null>(null);
  readonly busyId = signal<number | null>(null);
  readonly editError = signal('');
  readonly updateError = signal('');
  readonly seriesDates = signal<SeriesDate[]>([]);

  readonly editForm = new FormGroup({
    relationship: new FormControl<ClaimRelationship>('other', { nonNullable: true }),
    checks: new FormGroup(
      Object.fromEntries(CLAIM_CHECKS.map((check) => [check, new FormControl(false, { nonNullable: true })])),
    ),
    note: new FormControl('', { nonNullable: true }),
  });

  readonly updateForm = new FormGroup({
    // 0: the whole listing; else one of a series' dates.
    about: new FormControl(0, { nonNullable: true }),
    message: new FormControl('', { nonNullable: true }),
  });

  get relationships(): readonly ClaimRelationship[] {
    return RELATIONSHIPS;
  }

  get checks(): readonly string[] {
    return CLAIM_CHECKS;
  }

  get noteMax(): number {
    return CLAIM_HOW_TO_VERIFY_MAX;
  }

  ngOnInit(): void {
    this.access
      .getMyClaims()
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: (claims) => {
          this.claims.set(claims);
          this.loading.set(false);
        },
        error: () => {
          this.failed.set(true);
          this.loading.set(false);
        },
      });
  }

  relationshipLabel(relationship: ClaimRelationship): string {
    return RELATIONSHIP_LABELS[relationship];
  }

  statusLabel(claim: ClaimItem): string {
    return CLAIM_STATUS_LABELS[claim.status];
  }

  typeLabel(claim: ClaimItem): string {
    return TARGET_TYPE_LABELS[claim.target_type];
  }

  // For a claim whose listing has no name to show (EV7: an 18+ one while the
  // site lists none is still there, and the claim still stands).
  unnamed(claim: ClaimItem): string {
    return claim.target_withheld
      ? "A listing that isn't public right now"
      : 'A listing that has been removed';
  }

  sentOn(claim: ClaimItem): string {
    return formatEventShortDate(claim.created_us);
  }

  decidedOn(claim: ClaimItem): string {
    return claim.reviewed_us ? formatEventShortDate(claim.reviewed_us) : '';
  }

  isSeries(claim: ClaimItem): boolean {
    return claim.target_type === 'series';
  }

  // The ticks as a list and the note under them, not the stored "- " lines
  // (found in the 12/5 live walkthrough).
  howToVerify(claim: ClaimItem): { checks: string[]; note: string } {
    return readHowToVerify(claim.how_to_verify);
  }

  // --- A pending claim: change it ---

  startEdit(claim: ClaimItem): void {
    const { checks, note } = readHowToVerify(claim.how_to_verify);
    this.editForm.reset({
      relationship: claim.relationship,
      checks: Object.fromEntries(CLAIM_CHECKS.map((check) => [check, checks.includes(check)])),
      note,
    });
    this.editError.set('');
    this.closePanels();
    this.editingId.set(claim.id);
  }

  saveEdit(claim: ClaimItem): void {
    const value = this.editForm.getRawValue();
    const ticked = CLAIM_CHECKS.filter((check) => value.checks[check]);
    const howToVerify = howToVerifyText(ticked, value.note);
    if ([...howToVerify].length > CLAIM_HOW_TO_VERIFY_MAX) {
      this.editError.set(`Please keep this under ${CLAIM_HOW_TO_VERIFY_MAX} characters.`);
      return;
    }
    this.busyId.set(claim.id);
    this.access
      .updateMyClaim(claim.id, value.relationship, howToVerify)
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: (saved) => {
          this.replace(saved);
          this.busyId.set(null);
          this.editingId.set(null);
          this.toast.success('Saved.');
        },
        error: (error: unknown) => {
          this.busyId.set(null);
          this.editError.set(toFeedbackProblem(error).detail);
        },
      });
  }

  // --- An approved claim: send an update ---

  startUpdate(claim: ClaimItem): void {
    this.updateForm.reset({ about: 0, message: '' });
    this.updateError.set('');
    this.seriesDates.set([]);
    this.closePanels();
    this.updatingId.set(claim.id);
    if (this.isSeries(claim) && claim.target_path.startsWith(SERIES_PATH_PREFIX)) {
      this.community
        .getEventSeries(claim.target_path.slice(SERIES_PATH_PREFIX.length))
        .pipe(takeUntilDestroyed(this.destroyRef))
        .subscribe({
          next: (detail) =>
            this.seriesDates.set(
              detail.upcoming.map((event) => ({
                id: event.id,
                label: `${formatEventShortDate(event.starts_at_us)}, ${formatEventTime(event.starts_at_us)}`,
                title: `${event.title}, ${formatEventShortDate(event.starts_at_us)}`,
              })),
            ),
          // Without its dates, the update is about the whole series.
          error: () => this.seriesDates.set([]),
        });
    }
  }

  sendUpdate(claim: ClaimItem): void {
    const value = this.updateForm.getRawValue();
    const message = value.message.trim();
    if (!message) {
      this.updateError.set('Tell us what changed.');
      return;
    }
    const date = this.seriesDates().find((each) => each.id === value.about);
    this.send(
      claim,
      date
        ? this.ownerRequest('owner_update', 'event', date.id, eventPagePath(date.id), date.title, message)
        : this.ownerRequest('owner_update', claim.target_type, claim.target_id, claim.target_path, claim.target_name, message),
      "Sent. We'll take a look and update the listing.",
      (detail) => this.updateError.set(detail),
    );
  }

  // --- An approved claim: everything's still right ---

  confirmStillRight(claim: ClaimItem): void {
    this.closePanels();
    this.send(
      claim,
      this.ownerRequest('owner_confirmed', claim.target_type, claim.target_id, claim.target_path, claim.target_name, ''),
      "Thanks. We've noted it's all still right.",
      (detail) => this.toast.error(detail),
    );
  }

  // --- Withdraw a pending claim, or stop managing an approved one ---

  askToRemove(claim: ClaimItem): void {
    this.closePanels();
    this.confirmingId.set(claim.id);
  }

  cancelRemove(): void {
    this.confirmingId.set(null);
  }

  remove(claim: ClaimItem): void {
    this.confirmingId.set(null);
    this.busyId.set(claim.id);
    this.access
      .deleteMyClaim(claim.id)
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: () => {
          this.claims.update((claims) => claims.filter((each) => each.id !== claim.id));
          this.busyId.set(null);
          this.toast.success(claim.status === 'approved' ? "You're no longer managing it." : 'Withdrawn.');
        },
        error: (error: unknown) => {
          this.busyId.set(null);
          this.toast.error(toFeedbackProblem(error).detail);
        },
      });
  }

  closePanels(): void {
    this.editingId.set(null);
    this.updatingId.set(null);
    this.confirmingId.set(null);
  }

  private ownerRequest(
    kind: 'owner_update' | 'owner_confirmed',
    targetType: ReportRequest['target_type'],
    targetId: number,
    path: string,
    title: string,
    message: string,
  ): ReportRequest {
    return {
      kind,
      target_type: targetType,
      target_id: targetId,
      // The listing's page; a listing that has none is reported from here.
      page_path: path || '/account/contributions',
      page_title: title || 'Your contributions',
      message,
      reply_email: '',
      website: '',
    };
  }

  private send(
    claim: ClaimItem,
    request: ReportRequest,
    thanks: string,
    onRefused: (detail: string) => void,
  ): void {
    this.busyId.set(claim.id);
    this.access
      .sendReport(request, true)
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: () => {
          this.busyId.set(null);
          this.updatingId.set(null);
          this.toast.success(thanks);
        },
        error: (error: unknown) => {
          this.busyId.set(null);
          onRefused(toFeedbackProblem(error).detail);
        },
      });
  }

  private replace(saved: ClaimItem): void {
    this.claims.update((claims) => claims.map((each) => (each.id === saved.id ? saved : each)));
  }
}
