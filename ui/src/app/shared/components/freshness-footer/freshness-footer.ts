import { Component, computed, input } from '@angular/core';
import { ClaimableTargetType, TargetType } from '../../../core/feedback-access/feedback-access';
import { FreshnessStatus } from '../../../core/types/events.types';
import { formatMonthYear } from '../../../core/utils/events-date.utils';
import { ClaimListing } from '../claim-listing/claim-listing';
import { ReportListing } from '../report-listing/report-listing';

const CLAIMABLE: readonly TargetType[] = ['venue', 'organization', 'service_listing', 'series'];

// GD1 §7's freshness footer, which ends every listing page: "Verified
// {Month Year}" from the last human check (never hidden when stale — the
// honest date is the trust signal), plus a marker when the listing isn't
// simply open.
//
// CM1 §5.2: given what the page is of (`targetType`, `targetId`,
// `pageTitle`), it also offers "Something wrong or out of date? Tell us", and
// for a listing someone can own (§5.4), "Is this yours? Claim it".
@Component({
  selector: 'app-freshness-footer',
  imports: [ClaimListing, ReportListing],
  templateUrl: './freshness-footer.html',
  styleUrl: './freshness-footer.scss',
})
export class FreshnessFooter {
  readonly status = input.required<FreshnessStatus>();
  readonly lastVerifiedAtUs = input<number | null>(null);
  // What a closed listing is called: a series has "Ended", a venue "Closed".
  readonly closedLabel = input('Closed');
  readonly targetType = input<TargetType | null>(null);
  readonly targetId = input<number | null>(null);
  readonly pageTitle = input('');

  readonly verifiedText = computed(() => {
    const verifiedAtUs = this.lastVerifiedAtUs();
    return verifiedAtUs === null ? 'Not yet verified' : `Verified ${formatMonthYear(verifiedAtUs)}`;
  });

  readonly marker = computed(() => {
    switch (this.status()) {
      case 'closed':
        return this.closedLabel();
      case 'moved':
        return 'Moved';
      case 'seasonal':
        return 'Seasonal';
      default:
        return '';
    }
  });

  // The listing the links are about, when the page said.
  readonly target = computed(() => {
    const type = this.targetType();
    const id = this.targetId();
    const title = this.pageTitle();
    return type !== null && id !== null && title ? { type, id, title } : null;
  });

  readonly claimableType = computed(() => {
    const type = this.target()?.type;
    return type && CLAIMABLE.includes(type) ? (type as ClaimableTargetType) : null;
  });
}
