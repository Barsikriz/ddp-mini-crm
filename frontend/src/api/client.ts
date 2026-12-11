import axios from 'axios';

export const apiClient = axios.create({
  baseURL: '/api', // MSW будет перехватывать этот путь
  headers: {
    'Content-Type': 'application/json',
  },
});

// Перехватчик запросов (Request Interceptor)
apiClient.interceptors.request.use((config) => {
  const currentRole = localStorage.getItem('userRole') || 'manager'; 
  
  config.headers['X-User-Role'] = currentRole;
  
  return config;
});

// Перехватчик ответов (Response Interceptor) — для обработки ошибок
apiClient.interceptors.response.use(
  (response) => response,
  (error) => {
    console.error('API Error:', error.response?.data || error.message);
    return Promise.reject(error);
  }
);