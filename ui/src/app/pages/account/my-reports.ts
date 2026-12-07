import { Component, computed, DestroyRef, inject, OnInit, signal } from '@angular/core';
import { takeUntilDestroyed, toSignal } from '@angular/core/rxjs-interop';
import { FormControl, FormGroup, ReactiveFormsModule } from '@angular/forms';
import { RouterLink } from '@angular/router';
import { MatButtonModule } from '@angular/material/button';
import { MatCardModule } from '@angular/material/card';
import { provideNativeDateAdapter } from '@angular/material/core';
import { MAT_FORM_FIELD_DEFAULT_OPTIONS, MatFormFieldModule } from '@angular/material/form-field';
import { MatInputModule } from '@angular/material/input';
import { MatProgressSpinnerModule } from '@angular/material/progress-spinner';
import { MatRadioModule } from '@angular/material/radio';
import { SimpleDateComponent } from '@honuware/ui/controls';
import { ToastService } from '@honuware/ui/foundation';
import {
  FEEDBACK_ACCESS,
  OWNER_KINDS,
  REPORT_KINDS,
  REPORT_REPLY_EMAIL_MAX,
  ReportEdit,
  ReportItem,
  ReportKind,
  reportTakesDate,
  TargetType,
  toFeedbackProblem,
} from '../../core/feedback-access/feedback-access';
import { reportKindLabel, REPORT_STATUS_LABELS } from '../../core/feedback-access/feedback-labels';
import { datePickerValue, pickedDateText, pickerField } from '../../core/utils/date-picker-values';
import {
  formatEventShortDate,
  pacificDayKey,
  pacificInputsToUs,
} from '../../core/utils/events-date.utils';

type EditField = 'kind' | 'message' | 'effective_date_us' | 'reply_email';
const EDIT_FIELDS: readonly string[] = ['kind', 'message', 'effective_date_us', 'reply_email'];

interface FieldProblem {
  field: EditField;
  message: string;
}

// The date is a calendar day; noon Pacific keeps it that day anywhere.
const DATE_TIME = '12:00';

// "Your contributions" › Reports & tips (CM1 §5.5): what the member has sent
// while signed in, newest first, each with where it stands. While we haven't
// looked at one yet, it can be changed (its kind within its group, its words,
// its date and reply address) or withdrawn after a confirm in the page. A
// report about a health service is never kept with the account (pin-down 11),
// so it never shows here.
@Component({
  selector: 'app-my-reports',
  imports: [
    ReactiveFormsModule,
    RouterLink,
    MatButtonModule,
    MatCardModule,
    MatFormFieldModule,
    MatInputModule,
    MatProgressSpinnerModule,
    MatRadioModule,
    SimpleDateComponent,
  ],
  providers: [
    // The honuware picker's own date-adapter import doesn't reach it inside
    // another component's template, so the tab provides one.
    provideNativeDateAdapter(),
    { provide: MAT_FORM_FIELD_DEFAULT_OPTIONS, useValue: { appearance: 'outline' } },
  ],
  templateUrl: './my-reports.html',
  styleUrl: './contributions.scss',
})
export class MyReports implements OnInit {
  private access = inject(FEEDBACK_ACCESS);
  private toast = inject(ToastService);
  private destroyRef = inject(DestroyRef);

  readonly loading = signal(true);
  readonly failed = signal(false);
  readonly reports = signal<ReportItem[]>([]);
  readonly editingId = signal<number | null>(null);
  readonly saving = signal(false);
  readonly problem = signal<FieldProblem | null>(null);
  readonly confirmingId = signal<number | null>(null);
  readonly withdrawingId = signal<number | null>(null);
  // What the date picker starts from when the edit opens.
  readonly startDate = signal('');
  // What the report being edited is about: an event takes no "Since when?".
  private readonly editTargetType = signal<TargetType | ''>('');

  readonly editForm = new FormGroup({
    kind: new FormControl<ReportKind | ''>('', { nonNullable: true }),
    sinceDate: new FormControl('', { nonNullable: true }),
    message: new FormControl('', { nonNullable: true }),
    replyEmail: new FormControl('', { nonNullable: true }),
  });

  private readonly editKind = toSignal(this.editForm.controls.kind.valueChanges, {
    initialValue: '' as const,
  });

  constructor() {
    // An error goes once they change the form, so it doesn't linger after
    // they've fixed it; Save checks again.
    this.editForm.valueChanges.pipe(takeUntilDestroyed()).subscribe(() => this.problem.set(null));
  }

  get emailMax(): number {
    return REPORT_REPLY_EMAIL_MAX;
  }

  ngOnInit(): void {
    this.access
      .getMyReports()
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: (reports) => {
          this.reports.set(reports);
          this.loading.set(false);
        },
        error: () => {
          this.failed.set(true);
          this.loading.set(false);
        },
      });
  }

  // The listing it's about, or what the page was called when the listing is
  // gone; a tip is "A tip".
  title(report: ReportItem): string {
    if (report.kind === 'tip') return 'A tip';
    return report.target_name || report.page_title;
  }

  kindLabel(kind: ReportKind, report: ReportItem): string {
    return reportKindLabel(kind, report.target_type);
  }

  statusLabel(report: ReportItem): string {
    return REPORT_STATUS_LABELS[report.status];
  }

  sentOn(report: ReportItem): string {
    return formatEventShortDate(report.created_us);
  }

  since(report: ReportItem): string {
    return report.effective_date_us ? formatEventShortDate(report.effective_date_us) : '';
  }

  lookedOn(report: ReportItem): string {
    return report.reviewed_us ? formatEventShortDate(report.reviewed_us) : '';
  }

  // The kinds it may change to: the four report kinds, or the owner's two. A
  // tip and a photo-removal request keep theirs.
  kindsFor(report: ReportItem): readonly ReportKind[] {
    if (REPORT_KINDS.includes(report.kind)) return REPORT_KINDS;
    if (OWNER_KINDS.includes(report.kind)) return OWNER_KINDS;
    return [];
  }

  editTakesDate(): boolean {
    return reportTakesDate(this.editKind(), this.editTargetType());
  }

  // A computed, so the picker gets the same object until the kind changes.
  readonly datePickerField = computed(() =>
    pickerField(this.editKind() === 'moved' ? 'Moving' : 'Closing', false),
  );

  errorFor(field: EditField): string {
    const problem = this.problem();
    return problem?.field === field ? problem.message : '';
  }

  startEdit(report: ReportItem): void {
    const sinceDate = report.effective_date_us ? pacificDayKey(report.effective_date_us) : '';
    this.editForm.reset({
      kind: report.kind,
      sinceDate,
      message: report.message,
      replyEmail: report.reply_email,
    });
    this.startDate.set(datePickerValue(sinceDate));
    this.editTargetType.set(report.target_type);
    this.problem.set(null);
    this.confirmingId.set(null);
    this.editingId.set(report.id);
  }

  cancelEdit(): void {
    this.editingId.set(null);
    this.problem.set(null);
  }

  syncPicked(picker: SimpleDateComponent): void {
    this.editForm.controls.sinceDate.setValue(pickedDateText(picker.dateControl.value));
  }

  save(report: ReportItem): void {
    if (this.saving()) {
      return;
    }
    const value = this.editForm.getRawValue();
    const kind = (value.kind || report.kind) as ReportKind;
    const message = value.message.trim();
    const replyEmail = value.replyEmail.trim();
    const effectiveDateUs =
      reportTakesDate(kind, report.target_type) && value.sinceDate
        ? pacificInputsToUs(value.sinceDate, DATE_TIME)
        : undefined;
    const problem = this.check(kind, message, value.sinceDate, effectiveDateUs, replyEmail);
    this.problem.set(problem);
    if (problem) {
      return;
    }
    const edit: ReportEdit = { message, reply_email: replyEmail };
    if (this.kindsFor(report).length) {
      edit.kind = kind;
    }
    if (effectiveDateUs !== undefined && effectiveDateUs !== null) {
      edit.effective_date_us = effectiveDateUs;
    }
    this.saving.set(true);
    this.access
      .updateMyReport(report.id, edit)
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: (saved) => {
          this.reports.update((reports) => reports.map((each) => (each.id === saved.id ? saved : each)));
          this.saving.set(false);
          this.editingId.set(null);
          this.toast.success('Saved.');
        },
        error: (error: unknown) => {
          this.saving.set(false);
          const refused = toFeedbackProblem(error);
          if (refused.status === 400 && EDIT_FIELDS.includes(refused.field)) {
            this.problem.set({ field: refused.field as EditField, message: refused.detail });
          } else {
            this.toast.error(refused.detail);
          }
        },
      });
  }

  askToWithdraw(report: ReportItem): void {
    this.editingId.set(null);
    this.confirmingId.set(report.id);
  }

  cancelWithdraw(): void {
    this.confirmingId.set(null);
  }

  withdraw(report: ReportItem): void {
    this.confirmingId.set(null);
    this.withdrawingId.set(report.id);
    this.access
      .deleteMyReport(report.id)
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: () => {
          this.reports.update((reports) => reports.filter((each) => each.id !== report.id));
          this.withdrawingId.set(null);
          this.toast.success('Withdrawn.');
        },
        error: (error: unknown) => {
          this.withdrawingId.set(null);
          this.toast.error(toFeedbackProblem(error).detail);
        },
      });
  }

  private check(
    kind: ReportKind,
    message: string,
    sinceDate: string,
    effectiveDateUs: number | null | undefined,
    replyEmail: string,
  ): FieldProblem | null {
    if (!message && kind !== 'owner_confirmed') {
      return { field: 'message', message: 'Tell us what you noticed.' };
    }
    if (reportTakesDate(kind, this.editTargetType()) && sinceDate && effectiveDateUs === null) {
      return {
        field: 'effective_date_us',
        message: "That date didn't look right. Pick it from the calendar, or leave it blank.",
      };
    }
    if (replyEmail.length > REPORT_REPLY_EMAIL_MAX) {
      return { field: 'reply_email', message: 'That email address is too long.' };
    }
    if (replyEmail && !/^[^\s@]+@[^\s@.]+(\.[^\s@.]+)+$/.test(replyEmail)) {
      return { field: 'reply_email', message: "That doesn't look like an email address." };
    }
    return null;
  }
}
