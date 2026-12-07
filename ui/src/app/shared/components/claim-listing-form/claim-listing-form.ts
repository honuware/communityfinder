import { Component, DestroyRef, inject, input, OnInit, output, signal } from '@angular/core';
import { takeUntilDestroyed } from '@angular/core/rxjs-interop';
import { FormControl, FormGroup, ReactiveFormsModule } from '@angular/forms';
import { Router, RouterLink } from '@angular/router';
import { MatButtonModule } from '@angular/material/button';
import { MatCheckboxModule } from '@angular/material/checkbox';
import { MatFormFieldModule } from '@angular/material/form-field';
import { MatInputModule } from '@angular/material/input';
import { MatRadioModule } from '@angular/material/radio';
import { AuthService } from '@honuware/ui/auth';
import {
  CLAIM_HOW_TO_VERIFY_MAX,
  ClaimableTargetType,
  ClaimRelationship,
  FEEDBACK_ACCESS,
  FEEDBACK_ALREADY_CLAIMED,
  FEEDBACK_EMAIL_NOT_CONFIRMED,
  toFeedbackProblem,
} from '../../../core/feedback-access/feedback-access';
import {
  CLAIM_CHECKS,
  howToVerifyText,
  RELATIONSHIP_LABELS,
  RELATIONSHIPS,
} from '../../../core/feedback-access/feedback-labels';

export type ClaimFormState = 'open' | 'sending' | 'sent' | 'refused' | 'failed' | 'signIn';

type FixableField = 'relationship' | 'how_to_verify';

interface FieldProblem {
  field: FixableField;
  message: string;
}

const RELATIONSHIP_REQUIRED = 'How are you connected to it?';
const NOT_SENT = "We couldn't send your claim just now. Please try again in a moment.";

let nextId = 0;

// CM1 §5.4 (pin-down 8): "Is this yours?" A signed-in member says how they're
// connected, which of the three checks they can do, and anything else that
// helps. A curator checks it and emails them either way. Signed out, it sends
// the visitor to sign in and back.
@Component({
  selector: 'app-claim-listing-form',
  imports: [
    ReactiveFormsModule,
    RouterLink,
    MatButtonModule,
    MatCheckboxModule,
    MatFormFieldModule,
    MatInputModule,
    MatRadioModule,
  ],
  templateUrl: './claim-listing-form.html',
  styleUrl: './claim-listing-form.scss',
})
export class ClaimListingForm implements OnInit {
  private access = inject(FEEDBACK_ACCESS);
  private auth = inject(AuthService);
  private router = inject(Router);
  private destroyRef = inject(DestroyRef);

  readonly targetType = input.required<ClaimableTargetType>();
  readonly targetId = input.required<number>();
  readonly pageTitle = input.required<string>();
  readonly closed = output<void>();

  readonly state = signal<ClaimFormState>('open');
  // A refusal the claimant can't fix here (not confirmed, already claimed).
  readonly refusal = signal('');
  readonly unconfirmed = signal(false);
  readonly problem = signal<FieldProblem | null>(null);
  readonly headingId = `claim-listing-heading-${++nextId}`;

  readonly form = new FormGroup({
    relationship: new FormControl<ClaimRelationship | ''>('', { nonNullable: true }),
    checks: new FormGroup(
      Object.fromEntries(CLAIM_CHECKS.map((check) => [check, new FormControl(false, { nonNullable: true })])),
    ),
    note: new FormControl('', { nonNullable: true }),
  });

  constructor() {
    // An error goes once they change the form, so it doesn't linger after
    // they've fixed it; Send checks again.
    this.form.valueChanges.pipe(takeUntilDestroyed()).subscribe(() => this.problem.set(null));
  }

  // Getters, not fields: the unit-test transform can leave an imported
  // constant used as a whole field initializer undefined.
  get relationships(): readonly ClaimRelationship[] {
    return RELATIONSHIPS;
  }

  get checks(): readonly string[] {
    return CLAIM_CHECKS;
  }

  get noteMax(): number {
    return CLAIM_HOW_TO_VERIFY_MAX;
  }

  relationshipLabel(relationship: ClaimRelationship): string {
    return RELATIONSHIP_LABELS[relationship];
  }

  returnUrl(): string {
    const path = this.router.url.split(/[?#]/)[0];
    return path.startsWith('/') ? path : `/${path}`;
  }

  ngOnInit(): void {
    if (!this.auth.authData.isAuth) {
      this.state.set('signIn');
    }
  }

  errorFor(field: FixableField): string {
    const problem = this.problem();
    return problem?.field === field ? problem.message : '';
  }

  send(): void {
    if (this.state() === 'sending') {
      return;
    }
    const value = this.form.getRawValue();
    const ticked = CLAIM_CHECKS.filter((check) => value.checks[check]);
    const howToVerify = howToVerifyText(ticked, value.note);
    const problem = this.check(value.relationship, howToVerify);
    this.problem.set(problem);
    if (problem || !value.relationship) {
      return;
    }
    this.state.set('sending');
    this.access
      .claim({
        target_type: this.targetType(),
        target_id: this.targetId(),
        relationship: value.relationship,
        how_to_verify: howToVerify,
      })
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: () => this.state.set('sent'),
        error: (error: unknown) => this.onRefused(error),
      });
  }

  tryAgain(): void {
    this.state.set('open');
  }

  close(): void {
    this.closed.emit();
  }

  private check(relationship: ClaimRelationship | '', howToVerify: string): FieldProblem | null {
    if (!relationship) {
      return { field: 'relationship', message: RELATIONSHIP_REQUIRED };
    }
    if ([...howToVerify].length > CLAIM_HOW_TO_VERIFY_MAX) {
      return {
        field: 'how_to_verify',
        message: `Please keep this under ${CLAIM_HOW_TO_VERIFY_MAX} characters.`,
      };
    }
    return null;
  }

  private onRefused(error: unknown): void {
    const problem = toFeedbackProblem(error);
    if (problem.status === 400 && (problem.field === 'relationship' || problem.field === 'how_to_verify')) {
      this.problem.set({ field: problem.field, message: problem.detail });
      this.state.set('open');
      return;
    }
    if (problem.status === 401) {
      this.state.set('signIn');
      return;
    }
    if (problem.error_code === FEEDBACK_EMAIL_NOT_CONFIRMED || problem.error_code === FEEDBACK_ALREADY_CLAIMED) {
      this.unconfirmed.set(problem.error_code === FEEDBACK_EMAIL_NOT_CONFIRMED);
      this.refusal.set(problem.detail);
      this.state.set('refused');
      return;
    }
    this.refusal.set(NOT_SENT);
    this.state.set('failed');
  }
}
