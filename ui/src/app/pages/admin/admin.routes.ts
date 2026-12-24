import { Routes } from '@angular/router';
import { AdminGuard, ManageDataGuard } from '@honuware/ui/auth';
import { ManageEventsGuard } from '../../core/guards/manage-events.guard';
import {
  TableViewPageComponent,
  TableEditPageComponent,
  TableNewPageComponent,
} from '@honuware/ui/crud';
import { AdminDashboard } from './admin-dashboard';
import { AdminFeedbackPage } from './admin-feedback';
import { AdminPage } from './admin';
import { CurationEditPage } from './curation/curation-edit';
import { CurationGuard } from './curation/curation.guard';
import { CurationListPage } from './curation/curation-list';
import { MANAGE_DATA_CRUD_ACCESS } from './manage-data-create';
import { MANAGE_DATA_UPDATE_ACCESS } from './manage-data-update';
import { ManageEventsPage } from './manage-events';
import { ManageRolesPage } from './manage-roles';
import { ManageUsersPage } from './manage-users';
import { SiteSettingsPage } from './site-settings';
import { SubmissionSettingsPage } from './submission-settings';

// Mounted at /admin, behind AuthGuard + AdminAreaGuard: admins, events
// curators (CM3 Phase 2 §12.5), guide curators (CM3 OQ24) and developers (AD1).
//   /admin        → the dashboard landing (also @honuware/ui/crud's default
//                   adminHome, so an editor page's "back" returns here). It
//                   shows each person only the tiles they can use.
//   /admin/edit/:kind[/new|/:id] → the curator editors (AD1): venues, series,
//                   the vocabularies, event sources and the guide, for whoever
//                   the kind's table grants reach (CurationGuard).
//   /admin/tables → "Manage Data": the table-picker shell hosting the generic CRUD
//                   editor pages. The child paths sit directly under 'tables' so the
//                   full URLs match the library's default basePath '/admin/tables'
//                   ('/admin/tables/:tableName/view/:pageSize/:pageOffset', …) — no
//                   CRUD_EDITOR_ROUTES override needed. A developer's tool (AD1):
//                   ManageDataGuard, as the server's get_db_schema takes
//                   manage_data (the Developer role), admins included.
//   The Events pages: events curators and admins (ManageEventsGuard).
//   Users, Roles and Site settings stay admin-only (AdminGuard).
const routes: Routes = [
  { path: '', component: AdminDashboard },
  // Bespoke "assign people to a role" page (the Roles & Permissions dashboard tile).
  { path: 'roles', component: ManageRolesPage, canActivate: [AdminGuard] },
  // Bespoke Users page — search / edit / delete accounts (the Users dashboard tile).
  { path: 'users', component: ManageUsersPage, canActivate: [AdminGuard] },
  // Site settings (CM3 Phase 2 §13.3, OQ21): the upload limit, for the whole
  // site, so admins only (the server checks admin_portal too).
  { path: 'settings', component: SiteSettingsPage, canActivate: [AdminGuard] },
  // The feedback queue (CM1 §5.6): everyone the door lets in, each seeing the
  // items their permissions can act on (the server filters).
  { path: 'feedback', component: AdminFeedbackPage },
  // Bespoke event editor + review queue (the Events dashboard tile; EV2 §3.7).
  // Admins and events curators; the server checks manage_events on every call.
  { path: 'events', component: ManageEventsPage, canActivate: [ManageEventsGuard] },
  // The Event settings page (EV3 §5.6, EV4 §10.4): the submission rate limits
  // and pause switch, and the past-event settings. Ahead of any future
  // /admin/events/:id route.
  {
    path: 'events/settings',
    component: SubmissionSettingsPage,
    canActivate: [ManageEventsGuard],
  },
  // AD1: the curator editors. 'new' sits ahead of ':id' so it isn't read as one.
  { path: 'edit/:kind', component: CurationListPage, canActivate: [CurationGuard] },
  { path: 'edit/:kind/new', component: CurationEditPage, canActivate: [CurationGuard] },
  { path: 'edit/:kind/:id', component: CurationEditPage, canActivate: [CurationGuard] },
  {
    path: 'tables',
    component: AdminPage,
    canActivate: [ManageDataGuard],
    // Its adds are watched, so the page can say why a Create added nothing.
    providers: [MANAGE_DATA_CRUD_ACCESS],
    children: [
      { path: ':tableName/view/:pageSize/:pageOffset', component: TableViewPageComponent },
      {
        path: ':tableName/edit/:id',
        component: TableEditPageComponent,
        // Its updates are watched as well, so a refused Update says why.
        providers: [MANAGE_DATA_UPDATE_ACCESS],
      },
      { path: ':tableName/new', component: TableNewPageComponent },
    ],
  },
];

export default routes;
