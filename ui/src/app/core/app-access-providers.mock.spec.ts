import { provideHttpClient } from '@angular/common/http';
import { TestBed } from '@angular/core/testing';
import { AuthService } from '@honuware/ui/auth';
import { HONUWARE_API_BASE } from '@honuware/ui/access';
import { provideAppAccess } from './app-access-providers.mock';
import { AdultEventsMockStore } from './mock/adult-events-mock-store';

describe('provideAppAccess (offline)', () => {
  // EV7: a member's choice stays stored, but counts only while they're signed in.
  it('shows 18+ events to the opted-in member only while signed in', () => {
    const auth = { authData: { isAuth: true } };
    TestBed.configureTestingModule({
      providers: [
        provideHttpClient(),
        { provide: HONUWARE_API_BASE, useValue: '/api' },
        provideAppAccess(),
        { provide: AuthService, useValue: auth },
      ],
    });
    const store = TestBed.inject(AdultEventsMockStore);
    store.listed = true;
    store.optedIn = true;
    expect(store.shownToVisitor).toBe(true);
    auth.authData = { isAuth: false };
    expect(store.shownToVisitor).toBe(false);
  });
});
