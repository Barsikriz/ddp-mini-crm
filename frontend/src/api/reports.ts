import { apiClient } from './client';
import type { FunnelData, ReportFilters } from '../types/api';

// Получить данные для отчета "Воронка" (конверсия и длительность)
export const getFunnelReport = async (filters?: ReportFilters) => {
  const { data } = await apiClient.get<FunnelData[]>('/reports/funnel', { params: filters });
  return data;
};