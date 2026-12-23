import { Component } from '@angular/core';

// "18+ events are hidden." (EV7): under a list the server left 18+ events out
// of, so nobody takes a filtered calendar for the whole one. It never says how
// many, or which. A page shows it when its reply says `adult_hidden`.
@Component({
  selector: 'app-adult-hidden-note',
  templateUrl: './adult-hidden-note.html',
  styleUrl: './adult-hidden-note.scss',
})
export class AdultHiddenNote {}
