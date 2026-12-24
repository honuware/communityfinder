import { Component } from '@angular/core';

// "18+", in words, beside the title of an event or series for people 18 and
// older (EV7): the lists, the calendar, the pages, the review queue and "My
// submissions".
@Component({
  selector: 'app-adult-badge',
  template: `<span class="adult-badge">18+</span>`,
  styles: `
    .adult-badge {
      display: inline-block;
      padding: 0 6px;
      border: 1px solid currentColor;
      border-radius: 4px;
      font-size: 0.75rem;
      font-weight: 600;
      line-height: 1.4;
      white-space: nowrap;
      vertical-align: middle;
    }
  `,
})
export class AdultBadge {}
