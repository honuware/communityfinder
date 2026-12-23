import { NoAuthGuard } from '@honuware/ui/auth';
import { routes } from './app.routes';
import { RegisterPage } from './pages/register/register';

describe('app routes', () => {
  // EV7: our page around the library's form, which says where 18+ events are.
  it('sends /register to our registration page, for signed-out visitors', () => {
    const register = routes.find((route) => route.path === 'register')!;
    expect(register.component).toBe(RegisterPage);
    expect(register.canActivate).toEqual([NoAuthGuard]);
  });
});
