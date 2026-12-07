import { Provider } from '@angular/core';
import { CURATION_ACCESS } from './curation-access';
import { CurationHttpAccess } from './curation-access.http';
import { CurationMockAccess } from './curation-access.mock';

// Provide the CurationAccess seam — the offline mock (local) or the HTTP impl.
export function provideCurationAccess(useMock: boolean): Provider {
  return useMock
    ? { provide: CURATION_ACCESS, useClass: CurationMockAccess }
    : { provide: CURATION_ACCESS, useClass: CurationHttpAccess };
}
