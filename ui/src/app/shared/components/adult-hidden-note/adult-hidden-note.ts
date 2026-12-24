import { Component, inject } from '@angular/core';
import { toSignal } from '@angular/core/rxjs-interop';
import { Router, RouterLink } from '@angular/router';
import { map } from 'rxjs';
import { AuthService } from '@honuware/ui/auth';

// "18+ events are hidden." (EV7): under a list the server left 18+ events out
// of, so nobody takes a filtered calendar for the whole one. It never says how
// many, or which. A page shows it when its reply says `adult_hidden`. A member
// gets a link to the setting; anyone else, a sign-in that comes back here.
@Component({
  selector: 'app-adult-hidden-note',
  imports: [RouterLink],
  templateUrl: './adult-hidden-note.html',
  styleUrl: './adult-hidden-note.scss',
})
export class AdultHiddenNote {
  private router = inject(Router);

  readonly signedIn = toSignal(inject(AuthService).authData$.pipe(map((data) => data.isAuth)), {
    initialValue: false,
  });

  get here(): string {
    return this.router.url;
  }
}
