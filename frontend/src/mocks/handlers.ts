import { http, HttpResponse, delay } from 'msw';

// Обновили данные: добавили owner и entered_at
let mockLeads = [
  { lead_id: 1, name: 'ООО Альфа', source: 'site', owner: 'Терешин М.', current_stage: 'new', created_at: '2026-10-28', entered_at: '2026-10-28' },
  { lead_id: 2, name: 'ИП Петров', source: 'call', owner: 'Галкин А.', current_stage: 'new', created_at: '2026-11-01', entered_at: '2026-11-01' },
  { lead_id: 3, name: 'ООО Вектор', source: 'ads', owner: 'Терешин М.', current_stage: 'qualified', created_at: '2026-10-20', entered_at: '2026-10-30' },
  { lead_id: 4, name: 'ООО Гамма', source: 'site', owner: 'Захаров А.', current_stage: 'qualified', created_at: '2026-10-18', entered_at: '2026-10-25' },
  { lead_id: 5, name: 'АО Дельта', source: 'site', owner: 'Галкин А.', current_stage: 'proposal', created_at: '2026-10-15', entered_at: '2026-10-29' },
  { lead_id: 6, name: 'ООО Сигма', source: 'ads', owner: 'Терешин М.', current_stage: 'won', created_at: '2026-10-10', entered_at: '2026-11-02' },
  { lead_id: 7, name: 'ООО Омега', source: 'call', owner: 'Захаров А.', current_stage: 'lost', created_at: '2026-10-05', entered_at: '2026-10-27' },
];

export const handlers = [
  http.get('/api/leads', async ({ request }) => {
    await delay(300);
    const url = new URL(request.url);
    const source = url.searchParams.get('source');
    const manager = url.searchParams.get('manager');
    const dateFrom = url.searchParams.get('dateFrom');
    const dateTo = url.searchParams.get('dateTo');
    
    let filtered = mockLeads;
    
    if (source) filtered = filtered.filter(l => l.source === source);
    if (manager) filtered = filtered.filter(l => l.owner.includes(manager));
    
    // ЛОГИКА ФИЛЬТРАЦИИ ПО ДАТАМ
    if (dateFrom) filtered = filtered.filter(l => l.created_at >= dateFrom);
    if (dateTo) filtered = filtered.filter(l => l.created_at <= dateTo);
    
    return HttpResponse.json(filtered);
  }),

  http.patch('/api/leads/:id/stage', async ({ params, request }) => {
    const role = request.headers.get('X-User-Role');
    if (role === 'analyst') {
      return new HttpResponse(JSON.stringify({ error: 'Access denied' }), { status: 403 });
    }

    const { id } = params;
    const { stage } = await request.json() as { stage: string };
    
    const lead = mockLeads.find(l => l.lead_id === Number(id));
    if (lead) {
      lead.current_stage = stage;
      lead.entered_at = new Date().toISOString(); // Обновляем дату входа при смене стадии
    }
    return HttpResponse.json(lead);
  }),
];