import { useState, useEffect } from "react";
import TopoBackground from "@/components/kokonutui/topo-background";
import Header from "./components/HEADER";
import { KanbanBoard } from "./components/KanbanBoard";

export function App() {
  const [role, setRole] = useState(() => localStorage.getItem('userRole') || 'manager');
  const [filters, setFilters] = useState({ source: '', manager: '', dateFrom: '', dateTo: '' });

  useEffect(() => {
    localStorage.setItem('userRole', role);
  }, [role]);

  return (
    <div className="relative min-h-screen flex flex-col items-center">
      <TopoBackground className="absolute inset-0 h-screen w-full" />

      {/* Уменьшили gap и паддинги, чтобы доска заняла максимум места */}
      <div className="relative z-10 w-full flex flex-col gap-4 items-center p-4 max-w-[1400px] mx-auto">
        <Header currentRole={role} onRoleChange={setRole} />
        
        <div className="w-full">
          <KanbanBoard filters={filters} setFilters={setFilters} role={role} />
        </div>
      </div>
    </div>
  );
}

export default App;