import { Component, inject, signal } from '@angular/core';
import { takeUntilDestroyed } from '@angular/core/rxjs-interop';
import { Router, RouterOutlet } from '@angular/router';
import { distinctUntilChanged, filter, map, pairwise } from 'rxjs';
import { AuthService } from '@honuware/ui/auth';
import { Header } from './shared/components/header/header';
import { Footer } from './shared/components/footer/footer';

// The public pages that list events: home, the events pages and the guide. Not
// the submit form, which would lose what's typed in it.
const EVENT_PAGES = /^\/((events(?!\/submit)|guide)([/?#]|$)|[?#]|$)/;

@Component({
  selector: 'app-root',
  imports: [RouterOutlet, Header, Footer],
  templateUrl: './app.html',
  styleUrl: './app.scss',
})
export class App {
  // EV7: a member's lists can hold 18+ events. When they sign out (or their
  // session ends) on a page that lists events, the page is thrown away and
  // built again as a signed-out visitor's, so none stays on screen or in memory.
  readonly outlets = signal([0]);

  // Whether a page has opened yet. The footer waits for the first one: over an
  // empty page it sat in view, then jumped down once the page came in.
  readonly routed = signal(false);

  constructor() {
    const router = inject(Router);
    inject(AuthService)
      .authData$.pipe(
        map((data) => data.isAuth),
        distinctUntilChanged(),
        pairwise(),
        filter(([before, now]) => before && !now && EVENT_PAGES.test(router.url)),
        takeUntilDestroyed(),
      )
      .subscribe(() => this.outlets.update(([outlet]) => [outlet + 1]));
  }
}
