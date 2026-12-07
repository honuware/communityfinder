import { Component, computed, DestroyRef, inject, OnInit, signal } from '@angular/core';
import { takeUntilDestroyed, toSignal } from '@angular/core/rxjs-interop';
import { FormControl, FormGroup, ReactiveFormsModule } from '@angular/forms';
import { MatButtonModule } from '@angular/material/button';
import { MatCardModule } from '@angular/material/card';
import { MatFormFieldModule } from '@angular/material/form-field';
import { MatInputModule } from '@angular/material/input';
import { MatProgressSpinnerModule } from '@angular/material/progress-spinner';
import { MatSlideToggleModule } from '@angular/material/slide-toggle';
import { ToastService } from '@honuware/ui/foundation';
import {
  FEEDBACK_ACCESS,
  FeedbackNumberSetting,
  FeedbackNumberSettingKey,
  FeedbackSettings,
  FeedbackSettingsUpdate,
  toFeedbackProblem,
} from '../../core/feedback-access/feedback-access';

interface NumberField {
  key: FeedbackNumberSettingKey;
  label: string;
  hint: string;
}

const NUMBER_FIELDS: readonly NumberField[] = [
  {
    key: 'feedback_keep_days',
    label: 'Keep decided reports and tips for (days)',
    hint: "Reports and claims still waiting for a look are kept whatever this says.",
  },
  {
    key: 'feedback_message_max_length',
    label: 'Longest message (characters)',
    hint: 'For reports and tips. A claim\'s note has its own limit.',
  },
  {
    key: 'feedback_signed_out_visitor_hourly',
    label: 'Reports one signed-out visitor can send in an hour',
    hint: '',
  },
  {
    key: 'feedback_signed_out_site_hourly',
    label: 'Reports everyone signed out can send in an hour, together',
    hint: 'A ceiling for the whole site, against a flood.',
  },
  {
    key: 'feedback_member_hourly',
    label: 'Reports one member can send in an hour',
    hint: '',
  },
];

const NUMBER_KEYS: readonly FeedbackNumberSettingKey[] = NUMBER_FIELDS.map((field) => field.key);

// The Feedback card on Site settings (CM1 §5.8, OQ9, pin-downs 4 and 6): how
// long decided reports and tips are kept, whether people who aren't signed in
// can send them, how long a message may be, and the three hourly limits. Each
// number shows its default and allowed range as the server sends them; Save
// sends only what changed; "Reset to defaults" fills in the defaults for a
// Save to apply. Shortening the keeping period says what that does.
@Component({
  selector: 'app-feedback-settings-card',
  imports: [
    ReactiveFormsModule,
    MatButtonModule,
    MatCardModule,
    MatFormFieldModule,
    MatInputModule,
    MatProgressSpinnerModule,
    MatSlideToggleModule,
  ],
  templateUrl: './feedback-settings-card.html',
  styleUrl: './feedback-settings-card.scss',
})
export class FeedbackSettingsCard implements OnInit {
  private access = inject(FEEDBACK_ACCESS);
  private toast = inject(ToastService);
  private destroyRef = inject(DestroyRef);

  readonly loading = signal(true);
  readonly failed = signal(false);
  // The settings as last loaded or saved.
  readonly settings = signal<FeedbackSettings | null>(null);
  readonly saving = signal(false);
  readonly fieldErrors = signal<Partial<Record<FeedbackNumberSettingKey, string>>>({});
  readonly formError = signal('');

  readonly form = new FormGroup({
    feedback_keep_days: new FormControl<number | null>(null),
    feedback_message_max_length: new FormControl<number | null>(null),
    feedback_signed_out_visitor_hourly: new FormControl<number | null>(null),
    feedback_signed_out_site_hourly: new FormControl<number | null>(null),
    feedback_member_hourly: new FormControl<number | null>(null),
    feedback_accept_signed_out: new FormControl(true, { nonNullable: true }),
  });

  private readonly entered = toSignal(this.form.valueChanges, { initialValue: this.form.getRawValue() });

  readonly changed = computed(() => Object.keys(this.update()).length > 0);

  // Shortening the keeping period: decided items now past it go at the next
  // nightly clean-up.
  readonly shortenedTo = computed(() => {
    const saved = this.settings()?.feedback_keep_days.value;
    const entered = Number(this.entered().feedback_keep_days);
    return saved !== undefined && Number.isInteger(entered) && entered > 0 && entered < saved
      ? entered
      : null;
  });

  get fields(): readonly NumberField[] {
    return NUMBER_FIELDS;
  }

  range(key: FeedbackNumberSettingKey): FeedbackNumberSetting | null {
    return this.settings()?.[key] ?? null;
  }

  errorFor(key: FeedbackNumberSettingKey): string {
    return this.fieldErrors()[key] ?? '';
  }

  ngOnInit(): void {
    this.access
      .getSettings()
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: (settings) => {
          this.showSaved(settings);
          this.loading.set(false);
        },
        error: () => {
          this.failed.set(true);
          this.loading.set(false);
        },
      });
  }

  resetToDefaults(): void {
    const settings = this.settings();
    if (!settings) {
      return;
    }
    this.form.setValue({
      feedback_keep_days: settings.feedback_keep_days.default,
      feedback_message_max_length: settings.feedback_message_max_length.default,
      feedback_signed_out_visitor_hourly: settings.feedback_signed_out_visitor_hourly.default,
      feedback_signed_out_site_hourly: settings.feedback_signed_out_site_hourly.default,
      feedback_member_hourly: settings.feedback_member_hourly.default,
      feedback_accept_signed_out: settings.feedback_accept_signed_out.default,
    });
    this.fieldErrors.set({});
  }

  save(): void {
    this.fieldErrors.set({});
    this.formError.set('');
    const settings = this.settings();
    const update = this.update();
    if (!settings || Object.keys(update).length === 0) {
      return;
    }
    const errors: Partial<Record<FeedbackNumberSettingKey, string>> = {};
    for (const key of NUMBER_KEYS) {
      const value = update[key];
      const range = settings[key];
      if (value !== undefined && (!Number.isInteger(value) || value < range.min || value > range.max)) {
        errors[key] = rangeMessage(range);
      }
    }
    if (Object.keys(errors).length) {
      this.fieldErrors.set(errors);
      return;
    }
    this.saving.set(true);
    this.access
      .saveSettings(update)
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: (saved) => {
          this.saving.set(false);
          this.showSaved(saved);
          this.toast.success('Saved.');
        },
        error: (error: unknown) => {
          this.saving.set(false);
          const problem = toFeedbackProblem(error);
          const key = NUMBER_KEYS.find((each) => each === problem.field);
          if (key) {
            this.fieldErrors.set({ [key]: rangeMessage(settings[key]) });
          } else {
            this.formError.set(problem.detail);
          }
        },
      });
  }

  // What differs from what's saved, as the PATCH body. A blank number is NaN,
  // so it counts as changed and fails the range check.
  private update(): FeedbackSettingsUpdate {
    const settings = this.settings();
    const entered = this.entered();
    const update: FeedbackSettingsUpdate = {};
    if (!settings) {
      return update;
    }
    for (const key of NUMBER_KEYS) {
      const raw = entered[key];
      const value = raw === null || raw === undefined || (raw as unknown) === '' ? Number.NaN : Number(raw);
      if (value !== settings[key].value) {
        update[key] = value;
      }
    }
    if (entered.feedback_accept_signed_out !== settings.feedback_accept_signed_out.value) {
      update.feedback_accept_signed_out = entered.feedback_accept_signed_out;
    }
    return update;
  }

  private showSaved(settings: FeedbackSettings): void {
    this.settings.set(settings);
    this.form.setValue({
      feedback_keep_days: settings.feedback_keep_days.value,
      feedback_message_max_length: settings.feedback_message_max_length.value,
      feedback_signed_out_visitor_hourly: settings.feedback_signed_out_visitor_hourly.value,
      feedback_signed_out_site_hourly: settings.feedback_signed_out_site_hourly.value,
      feedback_member_hourly: settings.feedback_member_hourly.value,
      feedback_accept_signed_out: settings.feedback_accept_signed_out.value,
    });
  }
}

function rangeMessage(range: FeedbackNumberSetting): string {
  return `Enter a whole number from ${range.min.toLocaleString('en-US')} to ${range.max.toLocaleString('en-US')}.`;
}
