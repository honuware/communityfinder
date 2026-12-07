import { Component, DestroyRef, inject, OnInit, signal } from '@angular/core';
import { takeUntilDestroyed } from '@angular/core/rxjs-interop';
import { FormControl, FormGroup, ReactiveFormsModule } from '@angular/forms';
import { RouterLink } from '@angular/router';
import { MatButtonModule } from '@angular/material/button';
import { MatButtonToggleModule } from '@angular/material/button-toggle';
import { MatCardModule } from '@angular/material/card';
import { MatFormFieldModule } from '@angular/material/form-field';
import { MatInputModule } from '@angular/material/input';
import { MatProgressSpinnerModule } from '@angular/material/progress-spinner';
import { ToastService } from '@honuware/ui/foundation';
import {
  ClaimDecision,
  ClaimItem,
  ClaimStatus,
  FEEDBACK_ACCESS,
  REVIEW_NOTES_MAX,
  toFeedbackProblem,
} from '../../core/feedback-access/feedback-access';
import {
  CLAIM_STATUS_LABELS,
  readHowToVerify,
  RELATIONSHIP_LABELS,
  TARGET_TYPE_LABELS,
} from '../../core/feedback-access/feedback-labels';
import { formatEventShortDate } from '../../core/utils/events-date.utils';

const DECISION_WORDS: Record<ClaimDecision, { button: string; done: string }> = {
  approve: { button: 'Approve it', done: "Approved. We've emailed them." },
  reject: { button: 'Decline it', done: "Declined. We've emailed them." },
  revoke: { button: 'End it', done: "Ended. We've emailed them." },
};

// /admin/feedback › Claims (CM1 §5.6, pin-down 8): who says a listing is
// theirs, and how we can check. The check is the curator's judgment, with what
// they checked written in the notes (OQ7); the claimant gets an email either
// way. A pending claim is approved or declined; an approved one can be ended.
@Component({
  selector: 'app-feedback-queue-claims',
  imports: [
    ReactiveFormsModule,
    RouterLink,
    MatButtonModule,
    MatButtonToggleModule,
    MatCardModule,
    MatFormFieldModule,
    MatInputModule,
    MatProgressSpinnerModule,
  ],
  templateUrl: './feedback-queue-claims.html',
  styleUrl: './admin-feedback.scss',
})
export class FeedbackQueueClaims implements OnInit {
  private access = inject(FEEDBACK_ACCESS);
  private toast = inject(ToastService);
  private destroyRef = inject(DestroyRef);

  readonly status = signal<ClaimStatus | ''>('pending');
  readonly loading = signal(true);
  readonly failed = signal(false);
  readonly claims = signal<ClaimItem[]>([]);
  readonly deciding = signal<{ id: number; decision: ClaimDecision } | null>(null);
  readonly busy = signal(false);
  readonly decideError = signal('');

  readonly decideForm = new FormGroup({ notes: new FormControl('', { nonNullable: true }) });

  get notesMax(): number {
    return REVIEW_NOTES_MAX;
  }

  ngOnInit(): void {
    this.load();
  }

  setStatus(status: ClaimStatus | ''): void {
    this.status.set(status);
    this.load();
  }

  load(): void {
    this.loading.set(true);
    this.failed.set(false);
    this.access
      .getQueueClaims(this.status())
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

  statusLabel(claim: ClaimItem): string {
    return CLAIM_STATUS_LABELS[claim.status];
  }

  typeLabel(claim: ClaimItem): string {
    return TARGET_TYPE_LABELS[claim.target_type];
  }

  relationshipLabel(claim: ClaimItem): string {
    return RELATIONSHIP_LABELS[claim.relationship];
  }

  // The ticks as a list and the note under them, not the stored "- " lines
  // (found in the 12/5 live walkthrough).
  howToVerify(claim: ClaimItem): { checks: string[]; note: string } {
    return readHowToVerify(claim.how_to_verify);
  }

  claimedOn(claim: ClaimItem): string {
    return formatEventShortDate(claim.created_us);
  }

  decidedOn(claim: ClaimItem): string {
    return claim.reviewed_us ? formatEventShortDate(claim.reviewed_us) : '';
  }

  decisionButton(decision: ClaimDecision): string {
    return DECISION_WORDS[decision].button;
  }

  startDeciding(claim: ClaimItem, decision: ClaimDecision): void {
    this.decideForm.reset({ notes: '' });
    this.decideError.set('');
    this.deciding.set({ id: claim.id, decision });
  }

  cancelDeciding(): void {
    this.deciding.set(null);
  }

  decide(claim: ClaimItem): void {
    const deciding = this.deciding();
    if (!deciding || this.busy()) {
      return;
    }
    const notes = this.decideForm.controls.notes.value.trim();
    if ([...notes].length > REVIEW_NOTES_MAX) {
      this.decideError.set('Please keep the notes shorter.');
      return;
    }
    this.busy.set(true);
    this.access
      .reviewClaim(claim.id, deciding.decision, notes)
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: (decision) => {
          this.busy.set(false);
          this.deciding.set(null);
          this.claims.update((claims) =>
            claims.map((each) =>
              each.id === claim.id
                ? {
                    ...each,
                    status: decision.status as ClaimStatus,
                    review_notes: notes,
                    reviewed_us: Date.now() * 1000,
                  }
                : each,
            ),
          );
          const done = DECISION_WORDS[deciding.decision].done;
          this.toast.success(
            decision.emailed ? done : `${done.split('.')[0]}. The email to them didn't go; an admin alert says why.`,
          );
        },
        error: (error: unknown) => {
          this.busy.set(false);
          this.decideError.set(toFeedbackProblem(error).detail);
        },
      });
  }
}
