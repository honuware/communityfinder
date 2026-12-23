import { Component, computed, input, signal } from '@angular/core';
import { TargetType } from '../../../core/feedback-access/feedback-access';
import { ReportListingForm } from '../report-listing-form/report-listing-form';

// CM1 §5.2: "Something wrong or out of date? Tell us" under a listing. The
// link opens the report form in place. The form is what needs the site's
// services, so a page that never opens it needs nothing more.
@Component({
  selector: 'app-report-listing',
  imports: [ReportListingForm],
  host: {
    class: 'report-listing',
    // Which listing, for the page specs: "venue:4".
    '[attr.data-target]': 'target()',
  },
  template: `
    @if (open()) {
      <app-report-listing-form
        [targetType]="targetType()"
        [targetId]="targetId()"
        [pageTitle]="pageTitle()"
        (closed)="open.set(false)"
      />
    } @else {
      <button type="button" class="report-listing__link" (click)="open.set(true)">
        Something wrong or out of date? Tell us
      </button>
    }
  `,
  styles: `
    :host {
      display: block;
    }

    .report-listing__link {
      padding: 0;
      border: 0;
      background: none;
      font: inherit;
      font-size: 0.875rem;
      color: var(--mat-sys-primary);
      text-decoration: underline;
      cursor: pointer;
    }

    /* Phones, upright or on their side: 44px tall for a finger. */
    @media (max-width: 600px), (max-height: 500px) {
      .report-listing__link {
        min-height: 44px;
      }
    }
  `,
})
export class ReportListing {
  readonly targetType = input.required<TargetType>();
  readonly targetId = input.required<number>();
  readonly pageTitle = input.required<string>();

  readonly open = signal(false);
  readonly target = computed(() => `${this.targetType()}:${this.targetId()}`);
}
