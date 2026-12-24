import { Component, computed, DestroyRef, inject, OnInit, signal } from '@angular/core';
import { takeUntilDestroyed, toSignal } from '@angular/core/rxjs-interop';
import { RouterLink } from '@angular/router';
import { MatCardModule } from '@angular/material/card';
import { MatIconModule } from '@angular/material/icon';
import { AuthData, AuthService } from '@honuware/ui/auth';
import { FEEDBACK_ACCESS } from '../../core/feedback-access/feedback-access';
import { canManageData } from '../../core/guards/admin-area.guard';
import { canCurate, CurationAudience } from './curation/curation-kinds';

// Who a tile is for, matching its route's guard:
// - 'admins': Users, Roles and Site settings (AdminGuard);
// - a curation audience: the Events pages and the curator editors (AD1), for
//   whoever holds the permission their tables take (CurationGuard);
// - 'developers': Manage Data, for manage_data holders (ManageDataGuard, AD1);
// - 'everyone': Feedback, which lists what each person can act on.
type TileAudience = 'admins' | 'developers' | 'everyone' | CurationAudience;

interface AdminTile {
  title: string;
  description: string;
  icon: string;
  link: string;
  audience: TileAudience;
}

const FEEDBACK_LINK = '/admin/feedback';

const TILES: readonly AdminTile[] = [
  {
    title: 'Roles & Permissions',
    description: 'Assign people to roles',
    icon: 'manage_accounts',
    // The bespoke role-assignment page (role → people list + person autocomplete).
    link: '/admin/roles',
    audience: 'admins',
  },
  {
    title: 'Users',
    description: 'Search, edit, and manage accounts',
    icon: 'people',
    link: '/admin/users',
    audience: 'admins',
  },
  {
    title: 'Events',
    description: 'Review, add, and edit events',
    icon: 'event',
    // The bespoke event editor + pending queue (EV2 §3.7).
    link: '/admin/events',
    audience: 'events',
  },
  {
    title: 'Venues',
    description: 'Add venues and keep their facts up to date',
    icon: 'storefront',
    link: '/admin/edit/venues',
    audience: 'eventsOrGuide',
  },
  {
    title: 'Series',
    description: 'Recurring events: their details, tags, photo, and gallery',
    icon: 'event_repeat',
    link: '/admin/edit/series',
    audience: 'events',
  },
  {
    title: 'Lists',
    description: 'Categories, scenes, and neighborhoods',
    icon: 'label',
    link: '/admin/edit/categories',
    audience: 'events',
  },
  {
    title: 'Event sources',
    description: 'The feeds and sites events are found in',
    icon: 'rss_feed',
    link: '/admin/edit/event-sources',
    audience: 'events',
  },
  {
    title: 'Guide',
    description: 'Pages, venue profiles, organizations, places, and services',
    icon: 'menu_book',
    link: '/admin/edit/guide-pages',
    audience: 'guide',
  },
  {
    title: 'Feedback',
    description: 'Reports, tips and claims about listings',
    icon: 'feedback',
    // CM1 §5.6: the server lists what each person's permissions reach.
    link: FEEDBACK_LINK,
    audience: 'everyone',
  },
  {
    title: 'Site settings',
    description: 'Settings for the whole site, like the upload limit',
    icon: 'settings',
    // CM3 Phase 2 §13.3 (OQ21).
    link: '/admin/settings',
    audience: 'admins',
  },
  {
    title: 'Manage Data',
    description: 'Developer tool: the raw tables, with no undo',
    icon: 'storage',
    link: '/admin/tables',
    audience: 'developers',
  },
];

function canSee(tile: AdminTile, authData: AuthData): boolean {
  switch (tile.audience) {
    case 'admins':
      return authData.isAuth && authData.isAdmin;
    case 'developers':
      return canManageData(authData);
    case 'everyone':
      return true;
    default:
      return canCurate(authData, tile.audience);
  }
}

// The admin landing page (/admin): a grid of shortcut tiles into the admin
// functions; the editor pages' "back" (adminHome) returns here. Admins, events
// curators, guide curators and developers get here (AdminAreaGuard), and each
// sees only the tiles they can use:
// - an events curator gets Events, Venues, Series, Lists and Event sources;
// - a guide curator gets Venues and Guide (CM3 OQ24);
// - everyone gets Feedback, with how many items wait in their domains (CM1
//   §5.7): new reports and tips plus pending claims. No count if it can't load.
// - Manage Data is a developer's tool (AD1): only manage_data holders see it,
//   admins included only through the Developer role.
@Component({
  selector: 'app-admin-dashboard',
  imports: [RouterLink, MatCardModule, MatIconModule],
  templateUrl: './admin-dashboard.html',
  styleUrl: './admin-dashboard.scss',
})
export class AdminDashboard implements OnInit {
  private authService = inject(AuthService);
  private feedback = inject(FEEDBACK_ACCESS);
  private destroyRef = inject(DestroyRef);
  private readonly authData = toSignal(this.authService.authData$, {
    initialValue: this.authService.authData,
  });
  private readonly waiting = signal<number | null>(null);

  readonly tiles = computed(() => {
    const authData = this.authData();
    const waiting = this.waiting();
    return TILES.filter((tile) => canSee(tile, authData)).map((tile) => ({
      ...tile,
      counted: tile.link === FEEDBACK_LINK,
      count: tile.link === FEEDBACK_LINK && waiting ? waiting : null,
    }));
  });

  ngOnInit(): void {
    this.feedback
      .getSummary()
      .pipe(takeUntilDestroyed(this.destroyRef))
      .subscribe({
        next: (summary) => this.waiting.set(summary.new_reports + summary.pending_claims),
        error: () => this.waiting.set(null),
      });
  }
}
