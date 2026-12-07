import { Component, computed, input, signal } from '@angular/core';
import { ClaimableTargetType } from '../../../core/feedback-access/feedback-access';
import { ClaimListingForm } from '../claim-listing-form/claim-listing-form';

// CM1 §5.4: "Is this yours? Claim it" on a claimable listing (a venue, an
// organization, a series, a service). The link opens the claim form in place;
// only the form needs the site's services.
@Component({
  selector: 'app-claim-listing',
  imports: [ClaimListingForm],
  host: {
    class: 'claim-listing',
    '[attr.data-target]': 'target()',
  },
  template: `
    @if (open()) {
      <app-claim-listing-form
        [targetType]="targetType()"
        [targetId]="targetId()"
        [pageTitle]="pageTitle()"
        (closed)="open.set(false)"
      />
    } @else {
      <button type="button" class="claim-listing__link" (click)="open.set(true)">
        Is this yours? Claim it
      </button>
    }
  `,
  styles: `
    :host {
      display: block;
    }

    .claim-listing__link {
      padding: 0;
      border: 0;
      background: none;
      font: inherit;
      font-size: 0.875rem;
      color: var(--mat-sys-primary);
      text-decoration: underline;
      cursor: pointer;
    }
  `,
})
export class ClaimListing {
  readonly targetType = input.required<ClaimableTargetType>();
  readonly targetId = input.required<number>();
  readonly pageTitle = input.required<string>();

  readonly open = signal(false);
  readonly target = computed(() => `${this.targetType()}:${this.targetId()}`);
}
