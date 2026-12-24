import { Type } from '@angular/core';
import { TestBed } from '@angular/core/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { provideRouter } from '@angular/router';
import { provideHonuwareAccessMock } from '@honuware/ui/testing';
import { NEVER, Observable, of } from 'rxjs';
import { provideCommunityAccess } from '../../core/community-access/community-access.providers';
import { EVENT_SUBMISSIONS_ACCESS } from '../../core/event-submissions-access/event-submissions-access';
import { FEEDBACK_ACCESS } from '../../core/feedback-access/feedback-access';
import { MyListings } from './my-listings';
import { MyReports } from './my-reports';
import { MySubmissionsPage } from './my-submissions';

function render(component: Type<unknown>, reply: Observable<unknown[]>): HTMLElement {
  const get = () => reply;
  TestBed.configureTestingModule({
    providers: [
      provideRouter([]),
      provideNoopAnimations(),
      ...provideHonuwareAccessMock(),
      provideCommunityAccess(true),
      { provide: FEEDBACK_ACCESS, useValue: { getMyReports: get, getMyClaims: get } },
      { provide: EVENT_SUBMISSIONS_ACCESS, useValue: { getMine: get } },
    ],
  });
  const fixture = TestBed.createComponent(component);
  fixture.detectChanges();
  return fixture.nativeElement as HTMLElement;
}

// The site's footer waits while a page is marked .page-loading (app.scss).
describe('Account lists while loading', () => {
  const lists: [string, Type<unknown>][] = [
    ['My submissions', MySubmissionsPage],
    ['Reports & tips', MyReports],
    ['Listings you manage', MyListings],
  ];

  for (const [name, component] of lists) {
    it(`marks ${name} as loading while it waits`, () => {
      expect(render(component, NEVER).querySelector('.page-loading')).not.toBeNull();
    });

    it(`doesn't mark ${name} once it's in`, () => {
      expect(render(component, of([])).querySelector('.page-loading')).toBeNull();
    });
  }
});
