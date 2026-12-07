import { Component, inject, OnInit } from '@angular/core';
import { RouterLink } from '@angular/router';
import { PageMeta } from '../../core/utils/page-meta';
import { ReportListingForm } from '../../shared/components/report-listing-form/report-listing-form';

// /tips (CM1 §5.3, pin-down 7): "Tell us what we're missing", for a bar, a
// group, a place or a service we don't list. One message box: what it is, and
// where. Events go through the submit form, and the page says so plainly. A
// curator who adds the listing resolves the tip.
@Component({
  selector: 'app-tips',
  imports: [RouterLink, ReportListingForm],
  templateUrl: './tips.html',
  styleUrl: './tips.scss',
})
export class TipsPage implements OnInit {
  private pageMeta = inject(PageMeta);

  ngOnInit(): void {
    this.pageMeta.set({
      title: "Tell us what we're missing",
      description:
        "Know a bar, a group, a place or a service in Seattle and King County that we don't " +
        'list? Tell us about it.',
      canonicalPath: '/tips',
    });
  }
}
