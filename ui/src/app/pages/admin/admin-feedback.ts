import { Component, DestroyRef, inject, OnInit, signal } from '@angular/core';
import { takeUntilDestroyed, toSignal } from '@angular/core/rxjs-interop';
import { RouterLink } from '@angular/router';
import { MatButtonModule } from '@angular/material/button';
import { MatIconModule } from '@angular/material/icon';
import { FormControl, ReactiveFormsModule } from '@angular/forms';
import { MatRadioModule } from '@angular/material/radio';
import { MatTabsModule } from '@angular/material/tabs';
import { AuthService } from '@honuware/ui/auth';
import { ToastService } from '@honuware/ui/foundation';
import { map } from 'rxjs';
import { EmailPace, FEEDBACK_ACCESS, toFeedbackProblem } from '../../core/feedback-access/feedback-access';
import { EMAIL_PACE_LABELS, EMAIL_PACES } from '../../core/feedback-access/feedback-labels';
import { canManageEvents } from '../../core/guards/manage-events.guard';
import { FeedbackQueueClaims } from './feedback-queue-claims';
import { FeedbackQueueReports } from './feedback-queue-reports';

// /admin/feedback (CM1 §5.6), for everyone the admin door lets in: the
// reports, tips and claims their permissions can act on (pin-down 10; the
// server filters). At the top, "Email me about new items": each worker's own
// pace, saved at once (pin-down 12). Photo-removal requests still email events
// curators at once whatever the pace (OQ12), and the page says so to them.
@Component({
  selector: 'app-admin-feedback',
  imports: [
    ReactiveFormsModule,
    RouterLink,
    MatButtonModule,
    MatIconModule,
    MatRadioModule,
    MatTabsModule,
    FeedbackQueueClaims,
    FeedbackQueueReports,
  ],
  templateUrl: './admin-feedback.html',
  styleUrl: './admin-feedback.scss',
})
export class AdminFeedbackPage implements OnInit {
  private access = inject(FEEDBACK_ACCESS);
  private auth = inject(AuthService);
  private toast = inject(ToastService);
  private destroyRef = inject(DestroyRef);

  // A form control rather than a signal, so putting a failed choice back
  // always reaches the radios, even when the value is the one they last showed.
  readonly paceControl = new FormControl<EmailPace>('hourly', { nonNullable: true });
  readonly paceLoaded = signal(false);
  readonly paceFailed = signal(false);
  private savedPace: EmailPace = 'hourly';

  readonly managesEvents = toSignal(this.auth.authData$.pipe(map((authData) => canManageEvents(authData))), {
    initialValue: canManageEvents(this.auth.authData),
  });

  get paces(): readonly EmailPace[] {
    return EMAIL_PACES;
  }

  paceLabel(pace: EmailPace): string {
    return EMAIL_PACE_LABELS[pace];
  }

  ngOnInit(): void {
    this.access
      .getEmailPace()
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: (pace) => {
          this.savedPace = pace;
          this.paceControl.setValue(pace, { emitEvent: false });
          this.paceLoaded.set(true);
        },
        error: () => this.paceFailed.set(true),
      });
    this.paceControl.valueChanges
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe((pace) => this.savePace(pace));
  }

  // Saved at once; a failure puts the choice back.
  private savePace(pace: EmailPace): void {
    this.paceControl.disable({ emitEvent: false });
    this.access
      .setEmailPace(pace)
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: (saved) => {
          this.savedPace = saved;
          this.paceControl.setValue(saved, { emitEvent: false });
          this.paceControl.enable({ emitEvent: false });
          this.toast.success('Saved.');
        },
        error: (error: unknown) => {
          this.paceControl.setValue(this.savedPace, { emitEvent: false });
          this.paceControl.enable({ emitEvent: false });
          this.toast.error(toFeedbackProblem(error).detail);
        },
      });
  }
}
