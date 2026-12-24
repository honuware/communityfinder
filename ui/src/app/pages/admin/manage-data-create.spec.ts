import { TestBed } from '@angular/core/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { provideRouter, Router } from '@angular/router';
import { RouterTestingHarness } from '@angular/router/testing';
import { Observable, of, throwError } from 'rxjs';
import {
  ColumnDataInfo,
  CrudAccess,
  DatabaseSchema,
  HONUWARE_CRUD_ACCESS,
} from '@honuware/ui/access';
import { AuthService } from '@honuware/ui/auth';
import { provideHonuwareAccessMock } from '@honuware/ui/testing';
import { ADMIN_MOCK_SCHEMA, HONUWARE_MOCK_OPTIONS } from '../../core/mock/honuware-mock';
import routes from './admin.routes';
import { createProblem } from './manage-data-create';

const DEVELOPER = {
  isAuth: true,
  personId: 1,
  isAdmin: true,
  permissions: ['admin_portal', 'manage_data'],
};

// As the server sends one: its yes and no are 't' and 'f', not the booleans the
// library's type names.
function column(name: string, extra: Partial<ColumnDataInfo> = {}): ColumnDataInfo {
  const flags = {
    primary_key: false,
    unique: false,
    nullable: false,
    required: false,
    hidden: false,
    readonly: false,
  };
  const all: Record<string, unknown> = { column_name: name, type: 'VARCHAR', ...flags, ...extra };
  for (const flag of Object.keys(flags)) all[flag] = all[flag] ? 't' : 'f';
  return all as unknown as ColumnDataInfo;
}

// An organization as the server describes one: Kind, Status and Re-check Cadence
// are all marked required. The database has a default for the last two, which
// nothing here says.
const SCHEMA: DatabaseSchema = {
  ...ADMIN_MOCK_SCHEMA,
  root_tables: ['organizations'],
  nested_tables: [],
  tables: [
    {
      table_name: 'organizations',
      table_friendly_name: 'Organizations',
      description: '',
      primary_key: 'id',
      foreign_keys: [],
      columns: [
        column('id', { type: 'SERIAL', primary_key: true, readonly: true }),
        column('name', { label: 'Name', required: true }),
        column('slug', { label: 'Slug', required: true }),
        column('org_kind', {
          label: 'Kind',
          required: true,
          html_input_type: 'enum',
          enum_values: ['club-hobby', 'sports-league'],
        }),
        column('status', {
          label: 'Status',
          required: true,
          html_input_type: 'enum',
          enum_values: ['open', 'closed'],
        }),
        column('volatility_tier', {
          label: 'Re-check Cadence',
          required: true,
          html_input_type: 'enum',
          enum_values: ['monthly', 'annual'],
        }),
        column('mood', {
          label: 'Mood',
          html_input_type: 'enum',
          enum_values: ['calm', 'loud'],
        }),
        column('adult', { type: 'BOOLEAN', label: '18+', required: true, html_input_type: 'bool' }),
        column('created_us', { type: 'BIGINT', label: 'Created', required: true, readonly: true }),
      ],
    },
  ],
};

function text(element: Element | null | undefined): string {
  return (element?.textContent ?? '').replace(/\s+/g, ' ').trim();
}

// The real admin routes and the library's real form; only the answers are made up.
async function openNewOrganization(answer: () => Observable<void>) {
  const sent: Record<string, unknown>[] = [];
  TestBed.configureTestingModule({
    providers: [
      provideRouter([{ path: 'admin', children: routes }]),
      provideNoopAnimations(),
      provideHonuwareAccessMock(HONUWARE_MOCK_OPTIONS),
      { provide: AuthService, useValue: { authData: DEVELOPER, authData$: of(DEVELOPER) } },
    ],
  });
  const access = TestBed.inject(HONUWARE_CRUD_ACCESS);
  const stubs: Partial<CrudAccess> = {
    getDbSchema: () => of(SCHEMA),
    addItem: (body) => {
      sent.push(body.value as Record<string, unknown>);
      return answer();
    },
  };
  Object.assign(access, stubs);
  const harness = await RouterTestingHarness.create();
  const settle = async () => {
    harness.detectChanges();
    await harness.fixture.whenStable();
    harness.detectChanges();
  };
  await harness.navigateByUrl('/admin/tables/organizations/new');
  await settle();
  const page = harness.fixture.nativeElement as HTMLElement;
  return {
    sent,
    harness,
    settle,
    alert: () => text(page.querySelector('[role=alert]')),
    dropdown: (label: string) =>
      Array.from(page.querySelectorAll('hw-simple-enum mat-form-field')).find(
        (field) => text(field.querySelector('mat-label')) === label,
      )!,
    fill: async (id: string, value: string) => {
      const box = page.querySelector<HTMLInputElement>(`input#${id}`)!;
      box.value = value;
      box.dispatchEvent(new Event('input'));
      await settle();
    },
    choose: async (label: string, option: string) => {
      const field = Array.from(page.querySelectorAll('hw-simple-enum mat-form-field')).find(
        (each) => text(each.querySelector('mat-label')) === label,
      )!;
      field.querySelector<HTMLElement>('.mat-mdc-select-trigger')!.click();
      await settle();
      // The options open in an overlay, outside the page.
      Array.from(document.querySelectorAll<HTMLElement>('mat-option'))
        .find((each) => text(each) === option)!
        .click();
      await settle();
    },
    create: async () => {
      Array.from(page.querySelectorAll('button'))
        .find((button) => text(button) === 'Create')!
        .click();
      await settle();
    },
  };
}

const OTHER_REASONS =
  "Some fields are filled in for you when left empty, so if that isn't why, one of the values " +
  "isn't allowed, or another row already has it (a slug, for example).";

const refusal = (status: number) => () => throwError(() => ({ status }));

describe('Create on Manage Data', () => {
  // Break-it B1: the add answered 500 and the page said nothing.
  it('says Kind is still empty when a new organization is created without one', async () => {
    const page = await openNewOrganization(refusal(500));
    expect(page.alert()).toBe('');
    await page.fill('name', 'Replay Org');
    await page.fill('slug', 'replay-org');
    await page.create();
    expect(page.sent.length).toBe(1);
    expect(page.sent[0]['name']).toBe('Replay Org');
    expect(page.alert()).toBe(
      'Nothing was created. Required, and still empty: Kind, Status, Re-check Cadence. ' +
        OTHER_REASONS,
    );
  });

  // The review of B1's fix: the add fails on the slug, and the message blamed
  // the two dropdowns the database fills in itself.
  it('says a slug may be taken when only dropdowns with a default are left alone', async () => {
    const page = await openNewOrganization(refusal(500));
    await page.fill('name', 'Replay Org');
    await page.fill('slug', 'already-taken');
    await page.choose('Kind', 'club-hobby');
    await page.create();
    expect(page.sent).toEqual([
      { name: 'Replay Org', slug: 'already-taken', org_kind: 'club-hobby' },
    ]);
    expect(page.alert()).toContain('another row already has it (a slug, for example)');
    expect(page.alert()).toContain('filled in for you when left empty');
    expect(page.alert()).not.toContain('Kind');
  });

  it('says the sign-in may have ended when the add is refused', async () => {
    const page = await openNewOrganization(refusal(403));
    await page.fill('name', 'Replay Org');
    await page.create();
    expect(page.alert()).toContain('Your sign-in may have ended.');
  });

  it('drops the message on leaving the form', async () => {
    const page = await openNewOrganization(refusal(500));
    await page.create();
    expect(page.alert()).not.toBe('');
    await TestBed.inject(Router).navigateByUrl('/admin/tables/organizations/view/10/0');
    await page.settle();
    expect(page.alert()).toBe('');
  });

  it('says nothing when the add works', async () => {
    const page = await openNewOrganization(() => of(undefined));
    await page.fill('name', 'Replay Org');
    await page.create();
    expect(page.sent.length).toBe(1);
    expect(page.alert()).toBe('');
  });

  // Break-it B3: no asterisk, and aria-required read false.
  it('marks the Kind dropdown as required, and not an optional one', async () => {
    const page = await openNewOrganization(() => of(undefined));
    const kind = page.dropdown('Kind');
    expect(kind.querySelector('mat-select')!.getAttribute('aria-required')).toBe('true');
    expect(kind.querySelectorAll('.mat-mdc-form-field-required-marker').length).toBe(1);
    const mood = page.dropdown('Mood');
    expect(mood.querySelector('mat-select')!.getAttribute('aria-required')).toBe('false');
    expect(mood.querySelector('.mat-mdc-form-field-required-marker')).toBeNull();
  });
});

describe('createProblem', () => {
  const failed = (status: number, value: Record<string, unknown>) => ({
    tableName: 'organizations',
    value,
    status,
  });

  it('names every required field left empty, but no box or read-only one', () => {
    expect(createProblem(failed(500, { slug: '' }), SCHEMA)).toBe(
      'Nothing was created. Required, and still empty: Name, Slug, Kind, Status, ' +
        `Re-check Cadence. ${OTHER_REASONS}`,
    );
  });

  it('points at the values when nothing required is empty', () => {
    const value = {
      name: 'A',
      slug: 'a',
      org_kind: 'club-hobby',
      status: 'open',
      volatility_tier: 'annual',
    };
    expect(createProblem(failed(500, value), SCHEMA)).toBe(
      "Nothing was created: one of the values isn't allowed, or another row already has it " +
        '(a slug, for example).',
    );
  });

  it("does not say nothing was created when the server didn't answer", () => {
    expect(createProblem(failed(0, {}), SCHEMA)).toContain('may not have been created');
  });
});
