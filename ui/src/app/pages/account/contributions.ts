import { Component, computed, inject, OnInit } from '@angular/core';
import { toSignal } from '@angular/core/rxjs-interop';
import { ActivatedRoute, Router } from '@angular/router';
import { MatTabsModule } from '@angular/material/tabs';
import { map } from 'rxjs';
import { PageMeta } from '../../core/utils/page-meta';
import { MyListings } from './my-listings';
import { MyReports } from './my-reports';

const LISTINGS_TAB = 'listings';

// /account/contributions, "Your contributions" (CM1 §5.5): the reports and
// tips the member has sent while signed in, and the listings they manage.
// `?tab=listings` opens the second tab (the claim form links there).
@Component({
  selector: 'app-contributions',
  imports: [MatTabsModule, MyListings, MyReports],
  templateUrl: './contributions.html',
  styleUrl: './contributions.scss',
})
export class ContributionsPage implements OnInit {
  private route = inject(ActivatedRoute);
  private router = inject(Router);
  private pageMeta = inject(PageMeta);

  private readonly tab = toSignal(this.route.queryParamMap.pipe(map((params) => params.get('tab'))), {
    initialValue: null,
  });

  readonly tabIndex = computed(() => (this.tab() === LISTINGS_TAB ? 1 : 0));

  ngOnInit(): void {
    this.pageMeta.set({
      title: 'Your contributions',
      description: 'The reports, tips and claims you have sent.',
      canonicalPath: '/account/contributions',
    });
  }

  // Keeps the tab in the address, so a reload or a link comes back to it.
  onTab(index: number): void {
    void this.router.navigate([], {
      relativeTo: this.route,
      queryParams: { tab: index === 1 ? LISTINGS_TAB : null },
      replaceUrl: true,
    });
  }
}
