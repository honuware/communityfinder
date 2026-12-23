import { HttpErrorResponse } from '@angular/common/http';
import { Component, DestroyRef, effect, ElementRef, inject, OnInit, signal, viewChild } from '@angular/core';
import { takeUntilDestroyed } from '@angular/core/rxjs-interop';
import { MatCardModule } from '@angular/material/card';
import { MatCheckboxChange, MatCheckboxModule } from '@angular/material/checkbox';
import { ActivatedRoute } from '@angular/router';
import { COMMUNITY_ACCESS } from '../../core/community-access/community-access';

const NOT_SAVED = "That didn't save. Please try again.";

// The 18+ events card on My Account (EV7): the member's own "I'm 18 or older",
// saved as soon as it's ticked. Shown while the site lists 18+ events, and to a
// member who already turned them on, so they can always turn them off. If the
// choice can't be read, there's no card.
@Component({
  selector: 'app-adult-events-card',
  imports: [MatCardModule, MatCheckboxModule],
  templateUrl: './adult-events-card.html',
  styleUrl: './adult-events-card.scss',
})
export class AdultEventsCard implements OnInit {
  private access = inject(COMMUNITY_ACCESS);
  private route = inject(ActivatedRoute);
  private destroyRef = inject(DestroyRef);

  readonly shown = signal(false);
  readonly on = signal(false);
  readonly saving = signal(false);
  readonly saved = signal(false);
  readonly problem = signal('');

  private readonly card = viewChild('card', { read: ElementRef });

  constructor() {
    // "Show them" links to this card, which arrives after the page does.
    effect(() => {
      const element = this.card()?.nativeElement as HTMLElement | undefined;
      if (element && this.route.snapshot.fragment === 'adult-events') {
        element.scrollIntoView?.({ block: 'center' });
      }
    });
  }

  ngOnInit(): void {
    this.access
      .getEventPreferences()
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: (preferences) => {
          this.on.set(preferences.show_adult_events);
          this.shown.set(preferences.available || preferences.show_adult_events);
        },
        error: () => this.shown.set(false),
      });
  }

  choose(change: MatCheckboxChange): void {
    const show = change.checked;
    this.saving.set(true);
    this.saved.set(false);
    this.problem.set('');
    this.access
      .saveShowAdultEvents(show)
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: (preferences) => {
          this.saving.set(false);
          this.on.set(preferences.show_adult_events);
          this.saved.set(true);
        },
        error: (error: unknown) => {
          this.saving.set(false);
          // Back to what's stored.
          change.source.checked = !show;
          this.problem.set(refusal(error));
        },
      });
  }
}

// The site stopped listing them while the page was open: say that. Anything
// else is worth another try.
function refusal(error: unknown): string {
  const detail =
    error instanceof HttpErrorResponse && error.status === 409 ? error.error?.detail : '';
  return typeof detail === 'string' && detail ? detail : NOT_SAVED;
}
