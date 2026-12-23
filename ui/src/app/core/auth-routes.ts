import { AuthRoutes } from '@honuware/ui/auth';

// Where @honuware/ui's account pages live on this site (AUTH_ROUTES). Each path
// that names one of the library's pages needs its route in app.routes.ts.
export const APP_AUTH_ROUTES: AuthRoutes = {
  loginPath: '/login',
  registerPath: '/register',
  // Registering leads here. Without it people land on the login page with no
  // word about the email they have to open first.
  checkEmailPath: '/check-email',
  postLogoutPath: '/',
  mustChangePasswordPath: '/account/password',
  returnUrlAllowlist: ['/account', '/events', '/guide', '/tips', '/'],
};
