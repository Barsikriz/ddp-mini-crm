import { apiClient } from './client';
import type { ReportFilters } from '../types/api';

// Импорт CSV (идемпотентный, как требует ТЗ)
export const uploadCSV = async (file: File) => {
  const formData = new FormData();
  formData.append('file', file);
  
  const { data } = await apiClient.post('/import', formData, {
    headers: { 'Content-Type': 'multipart/form-data' },
  });
  return data;
};

// Экспорт CSV
export const exportCSV = async (filters?: ReportFilters) => {
  const response = await apiClient.get('/reports/export', {
    params: filters,
    responseType: 'blob', // Важно! Говорим axios, что мы скачиваем файл, а не JSON
  });

  // Создаем ссылку для скачивания файла в браузере
  const url = window.URL.createObjectURL(new Blob([response.data]));
  const link = document.createElement('a');
  link.href = url;
  link.setAttribute('download', 'funnel_report.csv');
  document.body.appendChild(link);
  link.click();
  link.remove();
};