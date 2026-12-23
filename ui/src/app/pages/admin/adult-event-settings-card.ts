import { Component, DestroyRef, inject, OnInit, signal } from '@angular/core';
import { takeUntilDestroyed } from '@angular/core/rxjs-interop';
import { FormControl, FormGroup, ReactiveFormsModule } from '@angular/forms';
import { MatButtonModule } from '@angular/material/button';
import { MatCardModule } from '@angular/material/card';
import { MatCheckboxModule } from '@angular/material/checkbox';
import { MatProgressSpinnerModule } from '@angular/material/progress-spinner';
import { ToastService } from '@honuware/ui/foundation';
import { toSubmissionProblem } from '../../core/event-submissions-access/event-submissions-access';
import {
  AdultEventSettings,
  EVENTS_ADMIN_ACCESS,
} from '../../core/events-admin-access/events-admin-access';

// The 18+ events card on the Site settings page (EV7): whether the site lists
// 18+ events at all. Off, the default, they aren't public anywhere, their own
// addresses included.
@Component({
  selector: 'app-adult-event-settings-card',
  imports: [
    ReactiveFormsModule,
    MatButtonModule,
    MatCardModule,
    MatCheckboxModule,
    MatProgressSpinnerModule,
  ],
  templateUrl: './adult-event-settings-card.html',
  styleUrl: './adult-event-settings-card.scss',
})
export class AdultEventSettingsCard implements OnInit {
  private access = inject(EVENTS_ADMIN_ACCESS);
  private toast = inject(ToastService);
  private destroyRef = inject(DestroyRef);

  readonly loading = signal(true);
  readonly failed = signal(false);
  readonly saving = signal(false);
  readonly error = signal('');
  // As last loaded or saved.
  private readonly saved = signal(false);
  readonly form = new FormGroup({ listed: new FormControl(false, { nonNullable: true }) });

  ngOnInit(): void {
    this.access
      .getAdultEventSettings()
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: (settings) => {
          this.show(settings);
          this.loading.set(false);
        },
        error: () => {
          this.failed.set(true);
          this.loading.set(false);
        },
      });
  }

  changed(): boolean {
    return this.form.controls.listed.value !== this.saved();
  }

  save(): void {
    this.error.set('');
    this.saving.set(true);
    this.access
      .saveAdultEventSettings({ adult_events_listed: this.form.controls.listed.value })
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: (settings) => {
          this.saving.set(false);
          this.show(settings);
          this.toast.success(
            settings.adult_events_listed
              ? 'Saved. 18+ events are listed now.'
              : "Saved. 18+ events aren't public now.",
          );
        },
        error: (error: unknown) => {
          this.saving.set(false);
          this.error.set(toSubmissionProblem(error).detail);
        },
      });
  }

  private show(settings: AdultEventSettings): void {
    this.saved.set(settings.adult_events_listed);
    this.form.controls.listed.setValue(settings.adult_events_listed);
  }
}
