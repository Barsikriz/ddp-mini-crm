export type Stage = 'new' | 'qualified' | 'proposal' | 'won' | 'lost';

export interface Lead {
  lead_id: number;
  created_at: string;
  entered_at: string; // <-- ДОБАВЛЕНО: дата входа на текущую стадию
  source: string;
  current_stage: Stage;
  owner: string;      // Имя менеджера
  name?: string | null;
}

export interface StageUpdatePayload {
  stage: Stage;
  reason?: string; // Обязательно при откате назад (согласно ТЗ)
}

export interface FunnelData {
  stage: Stage;
  count: number;
  conversion_percent: number;
  avg_duration_hours: number;
}

export interface ReportFilters {
  source?: string;
  manager?: string;
  dateFrom?: string;
  dateTo?: string;
}