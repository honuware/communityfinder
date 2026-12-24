import { TestBed } from '@angular/core/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { provideRouter } from '@angular/router';
import { provideHonuwareAccessMock } from '@honuware/ui/testing';
import { provideCommunityAccess } from '../../core/community-access/community-access.providers';
import { AdultEventsMockStore } from '../../core/mock/adult-events-mock-store';
import { NEVER } from 'rxjs';
import { EventSettingsService } from '../../core/services/event-settings.service';
import { RegisterPage } from './register';

function render(listed: boolean): HTMLElement {
  TestBed.configureTestingModule({
    imports: [RegisterPage],
    providers: [
      provideNoopAnimations(),
      provideRouter([]),
      provideHonuwareAccessMock(),
      provideCommunityAccess(true),
    ],
  });
  TestBed.inject(AdultEventsMockStore).listed = listed;
  const fixture = TestBed.createComponent(RegisterPage);
  fixture.detectChanges();
  return fixture.nativeElement as HTMLElement;
}

describe('RegisterPage', () => {
  it('says where 18+ events are turned on, only while the site lists them', () => {
    const note = "18 or older? Once you've signed in, you can turn on 18+ events in My Account.";
    const listed = render(true);
    expect(listed.querySelector('hw-register form')).not.toBeNull();
    expect(listed.textContent).toContain(note);
    TestBed.resetTestingModule();
    expect(render(false).textContent).not.toContain('18 or older?');
  });
  it('says nothing before the site settings have arrived', () => {
    TestBed.configureTestingModule({
      imports: [RegisterPage],
      providers: [
        provideNoopAnimations(),
        provideRouter([]),
        provideHonuwareAccessMock(),
        provideCommunityAccess(true),
        { provide: EventSettingsService, useValue: { settings$: NEVER } },
      ],
    });
    const fixture = TestBed.createComponent(RegisterPage);
    fixture.detectChanges();
    expect(fixture.nativeElement.textContent).not.toContain('18 or older?');
  });
});
