// src/components/KanbanBoard.tsx
import { useState, useEffect } from 'react';
import { getLeads, updateLeadStage } from '@/api/leads';
import type { Lead, Stage } from '@/types/api';
import './kanban.css'; // Импортируем новые стили
import { useRef } from 'react';

const STAGES = [
  { code: 'new', title: 'Новый' },
  { code: 'qualified', title: 'Квалифицирован' },
  { code: 'proposal', title: 'Предложение' },
  { code: 'terminal', title: 'Завершён' },
];

const isValidMove = (currentStage: string, targetStage: string) => {
  const order = { new: 1, qualified: 2, proposal: 3, won: 4, lost: 4 };
  const curOrder = order[currentStage as keyof typeof order];
  const targetOrder = order[targetStage as keyof typeof order];
  if (currentStage === 'won' || currentStage === 'lost') return false;
  return targetOrder === curOrder + 1;
};

const getDaysOnStage = (enteredAt: string) => {
  if (!enteredAt) return 0;
  const today = Date.now(); 
  const entered = new Date(enteredAt).getTime();
  const diff = Math.floor((today - entered) / (1000 * 60 * 60 * 24));
  return Math.max(0, diff);
};

interface KanbanBoardProps {
  filters: any;
  setFilters: (filters: any) => void;
  role: string;
}

export function KanbanBoard({ filters, setFilters, role }: KanbanBoardProps) {
  const [leads, setLeads] = useState<Lead[]>([]);
  const [toast, setToast] = useState({ visible: false, message: '' });
  const isReadOnly = role === 'analyst';

  const showToast = (message: string) => {
    setToast({ visible: true, message });
    setTimeout(() => setToast((prev) => ({ ...prev, visible: false })), 3000);
  };

  useEffect(() => {
    getLeads(filters).then(setLeads).catch(console.error);
  }, [filters]);

  const handleDrop = async (e: React.DragEvent, targetGroup: string) => {
    e.preventDefault();
    if (isReadOnly) return showToast('У вас нет прав на изменение статуса лида.');

    const leadId = Number(e.dataTransfer.getData('text/plain'));
    const lead = leads.find(l => l.lead_id === leadId);
    if (!lead) return;

    let targetStage: Stage = targetGroup as Stage;
    if (targetGroup === 'terminal') {
      if (lead.current_stage !== 'proposal') return showToast('Сначала переведите лид в Предложение.');
      const choice = window.prompt('Введите won (успешно) или lost (потерян):', 'won');
      if (choice !== 'won' && choice !== 'lost') return;
      targetStage = choice;
    }

    if (!isValidMove(lead.current_stage, targetStage)) {
      showToast('Недопустимый переход! Соблюдайте порядок стадий.');
      return;
    }

    try {
      const updated = await updateLeadStage(leadId, { stage: targetStage });
      setLeads(prev => prev.map(l => l.lead_id === leadId ? updated : l));
    } catch (error) {
      showToast('Ошибка при смене стадии на сервере');
    }
  };

  const handleDragStart = (e: React.DragEvent, id: number) => {
    if (isReadOnly) return e.preventDefault();
    e.dataTransfer.setData('text/plain', id.toString());
  };

  const handleFilterChange = (key: string, value: string) => {
    setFilters({ ...filters, [key]: value });
  };

  const dateFromRef = useRef<HTMLInputElement>(null);
  const dateToRef = useRef<HTMLInputElement>(null);

  return (
    <div className="kanban-wrapper">
      <main className="kanban">
        
        {/* Шапка внутри канбана */}
        <header className="kanban-header">
          {/* Увеличенный и вытянутый заголовок */}
          <h1 className="kanban-header__title">
            Д Д П · Канбан
          </h1>

          <div className="kanban-header__filters">
            {/* Источники */}
            <div className="pill">
              <select 
                value={filters.source}
                onChange={(e) => handleFilterChange('source', e.target.value)}
              >
                <option value="">Все источники</option>
                <option value="site">Сайт</option>
                <option value="call">Звонок</option>
                <option value="ads">Реклама</option>
              </select>
            </div>

            {/* Менеджеры */}
            <div className="pill">
              <select 
                value={filters.manager}
                onChange={(e) => handleFilterChange('manager', e.target.value)}
              >
                <option value="">Все менеджеры</option>
                <option value="Терешин">Терешин М.</option>
                <option value="Галкин">Галкин А.</option>
                <option value="Захаров">Захаров А.</option>
              </select>
            </div>

            {/* Даты (с кастомной иконкой) */}
            <div 
              className="pill pill--date" 
              onClick={() => dateFromRef.current?.showPicker()}
            >
              <input 
                ref={dateFromRef}
                type="date" 
                value={filters.dateFrom}
                onChange={(e) => handleFilterChange('dateFrom', e.target.value)}
                aria-label="Дата от"
              />
              <svg className="pill__icon" width="15" height="15" viewBox="0 0 16 16" fill="none" stroke="currentColor" strokeWidth="1.5" strokeLinecap="round" strokeLinejoin="round">
                <rect x="1.5" y="3" width="13" height="11.5" rx="2"/>
                <path d="M1.5 7h13M5 1.5v3M11 1.5v3"/>
              </svg>
            </div>

            <span style={{ color: 'var(--text)', margin: '0 5px' }}>→</span>

            <div 
              className="pill pill--date"
              onClick={() => dateToRef.current?.showPicker()}
            >
              <input 
                ref={dateToRef}
                type="date" 
                value={filters.dateTo}
                onChange={(e) => handleFilterChange('dateTo', e.target.value)}
                aria-label="Дата до"
              />
              <svg className="pill__icon" width="15" height="15" viewBox="0 0 16 16" fill="none" stroke="currentColor" strokeWidth="1.5" strokeLinecap="round" strokeLinejoin="round">
                <rect x="1.5" y="3" width="13" height="11.5" rx="2"/>
                <path d="M1.5 7h13M5 1.5v3M11 1.5v3"/>
              </svg>
            </div>

            {/* Круглая кнопка добавления */}
            {!isReadOnly && (
              <button 
                className="add-btn" 
                onClick={() => showToast('Здесь будет модальное окно создания лида')}
                title="Добавить лид"
              >
                <svg width="24" height="24" viewBox="0 0 30 30" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="round" strokeLinejoin="round" aria-hidden="true">
                  <circle cx="13" cy="9.5" r="5"></circle>
                  <path d="M3 26c0-5.5 4.5-9 10-9 1.6 0 3 .3 4.3.8"></path>
                  <path d="M23 18v8M19 22h8"></path>
                </svg>
              </button>
            )}
          </div>
        </header>

        {/* Доска */}
        <section className="kanban-board">
          {STAGES.map(group => {
            const colLeads = leads.filter(l => 
              group.code === 'terminal' ? ['won', 'lost'].includes(l.current_stage) : l.current_stage === group.code
            );
            
            const isCompleted = group.code === 'terminal';

            return (
              <div 
                key={group.code} 
                className={`kanban-board__col ${isCompleted ? 'kanban-board__col--completed' : ''}`}
                onDragOver={(e) => !isReadOnly && e.preventDefault()}
                onDrop={(e) => handleDrop(e, group.code)}
              >
                <div className="col__header">
                  <h2 className="col__title">{group.title}</h2>
                  <span className="count">{colLeads.length}</span>
                </div>
                
                <div className="col__card-box">
                  {colLeads.map(lead => {
                    const days = getDaysOnStage(lead.entered_at);
                    const isExpired = days > 5;

                    return (
                      <article
                        key={lead.lead_id}
                        draggable={!isReadOnly}
                        onDragStart={(e) => handleDragStart(e, lead.lead_id)}
                        className={`card ${isExpired ? 'card--expired' : ''}`}
                      >
                        <h3 className="card__title">{lead.name || `Лид #${lead.lead_id}`}</h3>
                        
                        <div className="card__mid">
                          <span className="tag tag--source">{lead.source}</span>
                          <span className="tag tag--manager">{lead.owner}</span>
                          {isCompleted && <span className="tag">{lead.current_stage === 'won' ? 'Успешно' : 'Потерян'}</span>}
                        </div>

                        <div className="card__footer">
                          <span className="card__text">создан<br/>{lead.created_at}</span>
                          {isExpired ? (
                            <span className="expired-badge">{days} дн. на<br/>стадии</span>
                          ) : (
                            <span className="card__text">{days} дн. на<br/>стадии</span>
                          )}
                        </div>
                      </article>
                    );
                  })}
                </div>
              </div>
            );
          })}
        </section>
      </main>

      {/* Toast */}
      <div className={`fixed bottom-6 right-6 z-50 transform transition-all duration-300 ease-in-out ${toast.visible ? 'translate-y-0 opacity-100' : 'translate-y-4 opacity-0 pointer-events-none'}`}>
        <div className="bg-red-500 text-white px-6 py-3 rounded-lg shadow-xl font-medium flex items-center gap-3">
          {toast.message}
        </div>
      </div>
    </div>
  );
}