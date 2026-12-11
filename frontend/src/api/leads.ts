import { apiClient } from './client';
import type { Lead, StageUpdatePayload, ReportFilters } from '../types/api';

// Получить список лидов (с фильтрами для канбана)
export const getLeads = async (filters?: ReportFilters) => {
  const { data } = await apiClient.get<Lead[]>('/leads', { params: filters });
  return data;
};

// Сменить стадию (для drag-and-drop на канбане)
export const updateLeadStage = async (leadId: number, payload: StageUpdatePayload) => {
  const { data } = await apiClient.patch<Lead>(`/leads/${leadId}/stage`, payload);
  return data;
};

// Создать нового лида
export const createLead = async (lead: Omit<Lead, 'lead_id' | 'created_at' | 'current_stage'>) => {
  const { data } = await apiClient.post<Lead>('/leads', { ...lead, current_stage: 'new' });
  return data;
};