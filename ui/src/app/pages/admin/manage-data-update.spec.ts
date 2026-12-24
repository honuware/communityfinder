import { createEnvironmentInjector, EnvironmentInjector } from '@angular/core';
import { TestBed } from '@angular/core/testing';
import { provideNoopAnimations } from '@angular/platform-browser/animations';
import { provideRouter, Router } from '@angular/router';
import { RouterTestingHarness } from '@angular/router/testing';
import { Observable, of, Subject, throwError } from 'rxjs';
import {
  ColumnDataInfo,
  CrudAccess,
  DatabaseSchema,
  HONUWARE_CRUD_ACCESS,
  HonuwareAccessProxy,
} from '@honuware/ui/access';
import { AuthService } from '@honuware/ui/auth';
import { provideHonuwareAccessMock } from '@honuware/ui/testing';
import { ADMIN_MOCK_SCHEMA, HONUWARE_MOCK_OPTIONS } from '../../core/mock/honuware-mock';
import routes from './admin.routes';
import { MANAGE_DATA_CRUD_ACCESS } from './manage-data-create';
import { MANAGE_DATA_UPDATE_ACCESS, updateProblem } from './manage-data-update';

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
        column('website', { label: 'Website' }),
        column('org_kind', {
          label: 'Kind',
          required: true,
          html_input_type: 'enum',
          enum_values: ['club-hobby', 'sports-league'],
        }),
        column('created_us', { type: 'BIGINT', label: 'Created', required: true, readonly: true }),
      ],
    },
  ],
};

const ROW: Record<string, string> = {
  id: '7',
  name: 'Replay Org',
  slug: 'replay-org',
  website: '',
  org_kind: 'club-hobby',
  created_us: '1',
};

function text(element: Element | null | undefined): string {
  return (element?.textContent ?? '').replace(/\s+/g, ' ').trim();
}

// The real admin routes and the library's real form; only the answers are made up.
async function openOrganization(answer: () => Observable<void>) {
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
  const names = Object.keys(ROW);
  const rows = { sortedColumnNames: names, dataTable: [names.map((name) => ROW[name])] };
  const stubs: Partial<CrudAccess> = {
    getDbSchema: () => of(SCHEMA),
    getRowByValues: () => of(rows),
    getRow: () => of(rows),
    getRowsByColumn: () => of({ ...rows, totalCount: 1 }),
    getFilteredTableRows: () => of({ ...rows, totalCount: 1 }),
    updateItem: (body) => {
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
  await harness.navigateByUrl('/admin/tables/organizations/edit/7');
  await settle();
  const page = harness.fixture.nativeElement as HTMLElement;
  const press = async (label: string) => {
    Array.from(page.querySelectorAll('button'))
      .find((button) => text(button) === label)!
      .click();
    await settle();
  };
  return {
    sent,
    settle,
    alert: () => text(page.querySelector('[role=alert]')),
    box: (id: string) => page.querySelector<HTMLInputElement>(`input#${id}`)!,
    fill: async (id: string, value: string) => {
      const box = page.querySelector<HTMLInputElement>(`input#${id}`)!;
      box.value = value;
      box.dispatchEvent(new Event('input'));
      await settle();
    },
    update: () => press('Update'),
  };
}

const BAD_VALUE =
  "one of the values isn't allowed, or another row already has it (a slug, for example).";

const refusal = (status: number) => () => throwError(() => ({ status }));

describe('Update on Manage Data', () => {
  // What was noticed: the update was refused and the page said nothing.
  it('says why when an update is refused', async () => {
    const page = await openOrganization(refusal(500));
    // The row came through the watched access, which passes every other call on.
    expect(page.box('name').value).toBe('Replay Org');
    expect(page.alert()).toBe('');
    await page.fill('slug', 'already-taken');
    await page.update();
    expect(page.sent.length).toBe(1);
    expect(page.sent[0]['slug']).toBe('already-taken');
    expect(page.alert()).toBe(`Nothing was saved: ${BAD_VALUE}`);
  });

  it('names a required field that was emptied', async () => {
    const page = await openOrganization(refusal(400));
    await page.fill('name', '');
    await page.update();
    expect(page.sent[0]['name']).toBe('');
    expect(page.alert()).toBe(
      `Nothing was saved. Required, and now empty: Name. If that isn't why, ${BAD_VALUE}`,
    );
  });

  it('says the sign-in may have ended when the update is refused for that', async () => {
    const page = await openOrganization(refusal(403));
    await page.update();
    expect(page.alert()).toContain('Your sign-in may have ended.');
    expect(page.alert()).toContain('press Update here');
  });

  it('drops the message when the next try works', async () => {
    let fail = true;
    const page = await openOrganization(() =>
      fail ? throwError(() => ({ status: 500 })) : of(undefined),
    );
    await page.update();
    expect(page.alert()).not.toBe('');
    fail = false;
    await page.update();
    expect(page.sent.length).toBe(2);
    expect(page.alert()).toBe('');
  });

  it('drops the message on leaving the form', async () => {
    const page = await openOrganization(refusal(500));
    await page.update();
    expect(page.alert()).not.toBe('');
    await TestBed.inject(Router).navigateByUrl('/admin/tables/organizations/new');
    await page.settle();
    expect(page.alert()).toBe('');
  });

  it('says nothing when the update works', async () => {
    const page = await openOrganization(() => of(undefined));
    await page.fill('name', 'Renamed Org');
    await page.update();
    expect(page.sent.length).toBe(1);
    expect(page.sent[0]['name']).toBe('Renamed Org');
    expect(page.alert()).toBe('');
  });
});

// The server takes one request at a time for a session, so the app's access
// sends them one after another. The edit route's access must stay in that line.
describe("Manage Data's edit access", () => {
  // The app's real queueing access over a server whose answers the test gives.
  function accesses() {
    const asked: string[] = [];
    const answers: Subject<unknown>[] = [];
    const ask = (name: string) => () => {
      asked.push(name);
      const answer = new Subject<unknown>();
      answers.push(answer);
      return answer;
    };
    const server = {
      getRowByValues: ask('getRowByValues'),
      getFilteredTableRows: ask('getFilteredTableRows'),
      updateItem: ask('updateItem'),
    };
    type ProxyParts = ConstructorParameters<typeof HonuwareAccessProxy>;
    const app = new HonuwareAccessProxy(
      server as unknown as ProxyParts[0],
      {} as ProxyParts[1],
      {} as ProxyParts[2],
    );
    TestBed.configureTestingModule({
      providers: [{ provide: HONUWARE_CRUD_ACCESS, useValue: app }],
    });
    // As the routes nest them: /admin/tables, then its edit route.
    const tablesRoute = createEnvironmentInjector(
      [MANAGE_DATA_CRUD_ACCESS],
      TestBed.inject(EnvironmentInjector),
    );
    const editRoute = createEnvironmentInjector([MANAGE_DATA_UPDATE_ACCESS], tablesRoute);
    const answer = (index: number) => {
      answers[index].next({});
      answers[index].complete();
    };
    return {
      asked,
      answer,
      tables: tablesRoute.get(HONUWARE_CRUD_ACCESS),
      edit: editRoute.get(HONUWARE_CRUD_ACCESS),
    };
  }

  it("waits for the table view's request that is still out before it reads the row", () => {
    const { asked, answer, tables, edit } = accesses();
    // An edit form opened once before, and its read answered.
    edit.getRowByValues('organizations', []).subscribe();
    answer(0);
    // The table view's rows are still loading when a row's edit is clicked.
    tables.getFilteredTableRows('organizations', 'id', true, 10, 0, []).subscribe();
    let row: unknown;
    edit.getRowByValues('organizations', []).subscribe((value) => (row = value));
    expect(asked).toEqual(['getRowByValues', 'getFilteredTableRows']);
    answer(1);
    expect(asked).toEqual(['getRowByValues', 'getFilteredTableRows', 'getRowByValues']);
    answer(2);
    expect(row).toEqual({});
  });

  it("holds the table view's request while the form's update is out", () => {
    const { asked, answer, tables, edit } = accesses();
    edit.updateItem({ table_name: 'organizations', column_name: 'id', column_value: '7', value: { id: '7' } }).subscribe();
    tables.getFilteredTableRows('organizations', 'id', true, 10, 0, []).subscribe();
    expect(asked).toEqual(['updateItem']);
    answer(0);
    expect(asked).toEqual(['updateItem', 'getFilteredTableRows']);
  });
});

describe('updateProblem', () => {
  const failed = (status: number, value: Record<string, unknown>) => ({
    tableName: 'organizations',
    value,
    status,
  });

  it('names only required fields sent empty, not an optional or a missing one', () => {
    expect(updateProblem(failed(500, { name: '', slug: '', website: '' }), SCHEMA)).toBe(
      `Nothing was saved. Required, and now empty: Name, Slug. If that isn't why, ${BAD_VALUE}`,
    );
    // Kind isn't in what was sent, which keeps the row's own.
    expect(updateProblem(failed(500, { name: 'A', slug: 'a' }), SCHEMA)).toBe(
      `Nothing was saved: ${BAD_VALUE}`,
    );
  });

  it('says the row is gone on a 404', () => {
    expect(updateProblem(failed(404, {}), SCHEMA)).toContain('no longer there');
  });

  it("does not say nothing was saved when the server didn't answer", () => {
    expect(updateProblem(failed(0, {}), SCHEMA)).toContain('may not have been saved');
  });
});
