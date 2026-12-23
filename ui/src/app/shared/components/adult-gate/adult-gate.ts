import { NgTemplateOutlet } from '@angular/common';
import {
  afterNextRender,
  Component,
  computed,
  contentChild,
  DOCUMENT,
  ElementRef,
  inject,
  Injector,
  input,
  signal,
  TemplateRef,
} from '@angular/core';
import { MatButtonModule } from '@angular/material/button';
import { Router } from '@angular/router';
import { AdultGateHint } from './adult-gate-hint';

// The answer lives in sessionStorage: it lasts until the tab closes, and it's
// never stored anywhere lasting or sent to the server (GD3 OQ1; the MHMDA-
// minded posture). Not cookies, not localStorage.
export const ADULT_OK_STORAGE_KEY = 'cf_adult_ok';

// GD3's 18+ interstitial (Q3b): a "this section is for adults" step in front
// of adult-flagged listings and pages. It is not age verification; WA has no
// age-verification law as of mid-2026.
//
// The gated body is an <ng-template>, so nothing in it is even created until
// the reader says yes; its photos don't load and its fetches don't run:
//
//   <app-adult-gate [adult]="venue.adult">
//     <ng-template>…the page…</ng-template>
//   </app-adult-gate>
//
// `adult` defaults to true. Pages pass a listing's flag, so the same wrapper
// passes non-adult content straight through.
//
// The words and the way back are the guide's unless a page gives its own, as
// the event and series pages do (EV7). One answer covers both.
//
// Whether the guide's adult pages should also carry a noindex tag is RT4's
// site-wide call (GD3 OQ4); nothing here sets one. An 18+ event's page does
// (PageMeta.setAdultPage).
@Component({
  selector: 'app-adult-gate',
  imports: [NgTemplateOutlet, MatButtonModule, AdultGateHint],
  templateUrl: './adult-gate.html',
  styleUrl: './adult-gate.scss',
})
export class AdultGate {
  private router = inject(Router);
  private injector = inject(Injector);
  private host = inject<ElementRef<HTMLElement>>(ElementRef);
  private storage = sessionStorageOf(inject(DOCUMENT));

  readonly adult = input(true);
  readonly heading = input('18+ section');
  readonly message = input(
    "This part of the guide covers adult venues and topics. It's for people 18 and older.",
  );
  // Where "Take me back" goes.
  readonly backPath = input('/guide');
  // Say that a member's account setting skips this gate. True of events and
  // series; the guide's own gate always asks.
  readonly accountHint = input(false);
  readonly body = contentChild.required(TemplateRef);

  private readonly accepted = signal(readAccepted(this.storage));
  readonly open = computed(() => !this.adult() || this.accepted());

  accept(): void {
    try {
      this.storage?.setItem(ADULT_OK_STORAGE_KEY, 'true');
    } catch {
      // Storage is off (some private modes): the answer holds for this page.
    }
    this.accepted.set(true);
    // The button that had the focus is gone. Without this, a keyboard or
    // screen-reader user would be sent past the page to the footer.
    afterNextRender(() => this.focusBody(), { injector: this.injector });
  }

  // The page's own heading, so it's read out and Tab goes on from there.
  private focusBody(): void {
    const target = this.host.nativeElement.querySelector('h1') ?? this.host.nativeElement;
    target.setAttribute('tabindex', '-1');
    target.focus();
  }

  decline(): void {
    void this.router.navigateByUrl(this.backPath());
  }
}

function sessionStorageOf(document: Document): Storage | null {
  try {
    return document.defaultView?.sessionStorage ?? null;
  } catch {
    return null;
  }
}

function readAccepted(storage: Storage | null): boolean {
  try {
    return storage?.getItem(ADULT_OK_STORAGE_KEY) === 'true';
  } catch {
    return false;
  }
}
