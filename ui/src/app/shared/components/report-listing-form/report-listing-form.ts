import {
  Component,
  computed,
  DestroyRef,
  DOCUMENT,
  inject,
  input,
  OnInit,
  output,
  signal,
} from '@angular/core';
import { takeUntilDestroyed, toSignal } from '@angular/core/rxjs-interop';
import { FormControl, FormGroup, ReactiveFormsModule } from '@angular/forms';
import { Router, RouterLink } from '@angular/router';
import { MatButtonModule } from '@angular/material/button';
import { provideNativeDateAdapter } from '@angular/material/core';
import { MAT_FORM_FIELD_DEFAULT_OPTIONS, MatFormFieldModule } from '@angular/material/form-field';
import { MatInputModule } from '@angular/material/input';
import { MatRadioModule } from '@angular/material/radio';
import { AuthService } from '@honuware/ui/auth';
import { SimpleDateComponent } from '@honuware/ui/controls';
import {
  FEEDBACK_ACCESS,
  FEEDBACK_RATE_LIMITED,
  FEEDBACK_SIGN_IN_REQUIRED,
  REPORT_KINDS,
  REPORT_REPLY_EMAIL_MAX,
  ReportKind,
  ReportRequest,
  reportTakesDate,
  TargetType,
  toFeedbackProblem,
} from '../../../core/feedback-access/feedback-access';
import { reportKindLabel } from '../../../core/feedback-access/feedback-labels';
import { SiteConfigService } from '../../../core/services/site-config.service';
import { pickedDateText, pickerField } from '../../../core/utils/date-picker-values';
import { pacificInputsToUs } from '../../../core/utils/events-date.utils';

export type ReportFormState = 'loading' | 'open' | 'sending' | 'sent' | 'failed' | 'signInOnly';

// The fields the visitor can fix; any other refusal falls back to email.
type FixableField = 'kind' | 'message' | 'effective_date_us' | 'reply_email';
const FIXABLE: readonly string[] = ['kind', 'message', 'effective_date_us', 'reply_email'];

interface FieldProblem {
  field: FixableField;
  message: string;
}

// The server's words (report_helper.cpp), checked here first.
const KIND_REQUIRED = 'Tell us what kind of change it is.';
const MESSAGE_REQUIRED = 'Tell us what you noticed.';
const TIP_REQUIRED = 'Tell us what it is, and where.';
const DATE_BAD = "That date didn't look right. Pick it from the calendar, or leave it blank.";
const EMAIL_TOO_LONG = 'That email address is too long.';
const EMAIL_BAD = "That doesn't look like an email address.";
const NOT_SENT = "We couldn't send this just now.";
const RATE_LIMITED = "You've sent several in the last hour.";
const DEFAULT_MESSAGE_MAX = 2000;

// The date is a calendar day; noon Pacific keeps it that day anywhere.
const DATE_TIME = '12:00';

let nextId = 0;

// CM1 §5.2 and §5.3: the report form, and (with no target) the tip form.
//
// - A report: the four kinds as radio buttons; for "It's closed" and "It
//   moved", an optional "Since when?" date; the message; an optional reply
//   address; the hidden `website` field.
// - A tip: one message box, "what it is, and where".
//
// Signed out, it says what an account adds and that an anonymous report can't
// be changed later, and it goes to the public POST. Signed in, it goes to
// /mine, tied to the account. While the admin switch is off, a signed-out
// visitor sees only "Sign in to tell us" (pin-down 5). It checks the server's
// rules first, with the same words; when sending fails it offers the site's
// address with the report written out.
@Component({
  selector: 'app-report-listing-form',
  imports: [
    ReactiveFormsModule,
    RouterLink,
    MatButtonModule,
    MatFormFieldModule,
    MatInputModule,
    MatRadioModule,
    SimpleDateComponent,
  ],
  providers: [
    // The honuware picker's own date-adapter import doesn't reach it inside
    // another component's template, so the form provides one.
    provideNativeDateAdapter(),
    { provide: MAT_FORM_FIELD_DEFAULT_OPTIONS, useValue: { appearance: 'outline' } },
  ],
  templateUrl: './report-listing-form.html',
  styleUrl: './report-listing-form.scss',
})
export class ReportListingForm implements OnInit {
  private access = inject(FEEDBACK_ACCESS);
  private auth = inject(AuthService);
  private siteConfig = inject(SiteConfigService);
  private router = inject(Router);
  private document = inject(DOCUMENT);
  private destroyRef = inject(DestroyRef);

  // What it's about; none for a tip.
  readonly targetType = input<TargetType | null>(null);
  readonly targetId = input<number | null>(null);
  // What the page is of ("The Cuff").
  readonly pageTitle = input.required<string>();
  // The tips page has nowhere to go back to.
  readonly cancellable = input(true);
  readonly closed = output<void>();

  readonly state = signal<ReportFormState>('loading');
  readonly signedIn = signal(false);
  // Whether the last one sent went with the account (not for a health
  // listing), so the thanks only points to "Your contributions" when it's there.
  readonly keptWithAccount = signal(false);
  readonly messageMax = signal(DEFAULT_MESSAGE_MAX);
  readonly failure = signal('');
  readonly problem = signal<FieldProblem | null>(null);
  readonly headingId = `report-listing-heading-${++nextId}`;

  readonly form = new FormGroup({
    kind: new FormControl<ReportKind | ''>('', { nonNullable: true }),
    sinceDate: new FormControl('', { nonNullable: true }),
    message: new FormControl('', { nonNullable: true }),
    replyEmail: new FormControl('', { nonNullable: true }),
    website: new FormControl('', { nonNullable: true }),
  });

  private readonly kind = toSignal(this.form.controls.kind.valueChanges, { initialValue: '' as const });

  constructor() {
    // An error goes once they change the form, so it doesn't linger after
    // they've fixed it; Send checks again.
    this.form.valueChanges.pipe(takeUntilDestroyed()).subscribe(() => this.problem.set(null));
  }

  readonly isTip = computed(() => this.targetType() === null);
  readonly takesDate = computed(() => reportTakesDate(this.kind(), this.targetType()));
  readonly datePickerField = computed(() =>
    pickerField(this.kind() === 'moved' ? 'Moving' : 'Closing', false),
  );
  readonly heading = computed(() =>
    this.isTip() ? 'Your tip' : `Something wrong with ${this.pageTitle()}?`,
  );

  // Where the visitor is, for sign-in to come back to.
  returnUrl(): string {
    return this.pagePath();
  }

  // The same report, written out for the visitor's own email. A method, not a
  // computed: it reads the form, which isn't a signal.
  mailtoHref(): string {
    const value = this.form.getRawValue();
    const page = `${this.document.location?.origin ?? ''}${this.pagePath()}`;
    const lines = this.isTip()
      ? ['A tip for the guide:', '', value.message.trim()]
      : [
          `About: ${this.pageTitle()} (${page})`,
          `What's changed: ${value.kind ? reportKindLabel(value.kind, this.targetType()) : ''}`,
          ...(this.takesDate() && value.sinceDate ? [`Since: ${value.sinceDate}`] : []),
          '',
          value.message.trim(),
        ];
    const subject = this.isTip() ? 'A tip' : `Report: ${this.pageTitle()}`;
    return (
      `mailto:${this.contactEmail}` +
      `?subject=${encodeURIComponent(subject)}` +
      `&body=${encodeURIComponent(lines.join('\n'))}`
    );
  }

  // Getters, not fields: the unit-test transform can leave an imported
  // constant used as a whole field initializer undefined.
  get kinds(): readonly ReportKind[] {
    return REPORT_KINDS;
  }

  get emailMax(): number {
    return REPORT_REPLY_EMAIL_MAX;
  }

  get contactEmail(): string {
    return this.siteConfig.config.contactEmail;
  }

  kindLabel(kind: ReportKind): string {
    return reportKindLabel(kind, this.targetType());
  }

  ngOnInit(): void {
    this.auth.authData$
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe((authData) => this.signedIn.set(authData.isAuth));
    this.access
      .getPolicy()
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: (policy) => {
          this.messageMax.set(policy.message_max_length);
          this.state.set(!policy.accepts_signed_out && !this.signedIn() ? 'signInOnly' : 'open');
        },
        // The server checks again; the form opens with the default length.
        error: () => this.state.set('open'),
      });
  }

  errorFor(field: FixableField): string {
    const problem = this.problem();
    return problem?.field === field ? problem.message : '';
  }

  syncPicked(picker: SimpleDateComponent): void {
    this.form.controls.sinceDate.setValue(pickedDateText(picker.dateControl.value));
  }

  send(): void {
    if (this.state() === 'sending') {
      return;
    }
    const value = this.form.getRawValue();
    const kind: ReportKind | '' = this.isTip() ? 'tip' : value.kind;
    const message = value.message.trim();
    const replyEmail = value.replyEmail.trim();
    const effectiveDateUs =
      reportTakesDate(kind, this.targetType()) && value.sinceDate
        ? pacificInputsToUs(value.sinceDate, DATE_TIME)
        : undefined;
    const problem = this.check(kind, message, value.sinceDate, effectiveDateUs, replyEmail);
    this.problem.set(problem);
    if (problem || !kind) {
      return;
    }
    const request: ReportRequest = {
      kind,
      page_path: this.pagePath(),
      page_title: this.pageTitle(),
      message,
      reply_email: replyEmail,
      website: value.website,
    };
    const targetType = this.targetType();
    const targetId = this.targetId();
    if (targetType !== null && targetId !== null) {
      request.target_type = targetType;
      request.target_id = targetId;
    }
    if (effectiveDateUs !== undefined && effectiveDateUs !== null) {
      request.effective_date_us = effectiveDateUs;
    }
    this.state.set('sending');
    this.access
      .sendReport(request, this.signedIn())
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: (sent) => {
          this.keptWithAccount.set(sent.kept_with_account);
          this.state.set('sent');
        },
        error: (error: unknown) => this.onRefused(error),
      });
  }

  // Back to the form, with what was typed.
  tryAgain(): void {
    this.failure.set('');
    this.state.set('open');
  }

  // A tip page starts a fresh form; a listing's closes.
  another(): void {
    this.form.reset();
    this.problem.set(null);
    this.state.set('open');
  }

  close(): void {
    this.closed.emit();
  }

  private check(
    kind: ReportKind | '',
    message: string,
    sinceDate: string,
    effectiveDateUs: number | null | undefined,
    replyEmail: string,
  ): FieldProblem | null {
    if (!kind) {
      return { field: 'kind', message: KIND_REQUIRED };
    }
    if (!message) {
      return { field: 'message', message: this.isTip() ? TIP_REQUIRED : MESSAGE_REQUIRED };
    }
    if ([...message].length > this.messageMax()) {
      return {
        field: 'message',
        message: `Please keep your message under ${this.messageMax()} characters.`,
      };
    }
    if (reportTakesDate(kind, this.targetType()) && sinceDate && effectiveDateUs === null) {
      return { field: 'effective_date_us', message: DATE_BAD };
    }
    if (replyEmail.length > REPORT_REPLY_EMAIL_MAX) {
      return { field: 'reply_email', message: EMAIL_TOO_LONG };
    }
    if (replyEmail && !looksLikeEmail(replyEmail)) {
      return { field: 'reply_email', message: EMAIL_BAD };
    }
    return null;
  }

  // A refusal about something the visitor typed goes by that field. The
  // switch turned off since the form opened shows "Sign in to tell us".
  // Anything else (the limit, the network) offers the email instead.
  private onRefused(error: unknown): void {
    const problem = toFeedbackProblem(error);
    if (problem.status === 400 && FIXABLE.includes(problem.field)) {
      this.problem.set({ field: problem.field as FixableField, message: problem.detail });
      this.state.set('open');
      return;
    }
    if (problem.error_code === FEEDBACK_SIGN_IN_REQUIRED && !this.signedIn()) {
      this.state.set('signInOnly');
      return;
    }
    const rateLimited = problem.status === 429 || problem.error_code === FEEDBACK_RATE_LIMITED;
    this.failure.set(rateLimited ? RATE_LIMITED : NOT_SENT);
    this.state.set('failed');
  }

  // Where the visitor is on this site: the path alone, no query or fragment.
  private pagePath(): string {
    const path = this.router.url.split(/[?#]/)[0];
    return path.startsWith('/') ? path : `/${path}`;
  }
}

// The server's rule: one @, something before it, a dotted domain, no spaces.
function looksLikeEmail(text: string): boolean {
  return /^[^\s@]+@[^\s@.]+(\.[^\s@.]+)+$/.test(text);
}
