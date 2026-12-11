import MorphicNavBar from "@/components/kokonutui/morphic-navbar";
import ProfileDropdown from "@/components/kokonutui/profile-dropdown";

interface HeaderProps {
  currentRole: string;
  onRoleChange: (role: string) => void;
}

export default function Header({ currentRole, onRoleChange }: HeaderProps) {
  const myNavItems = {
    "#main": { name: "Канбан" },
    "#canban": { name: "Отчёты" },
    "#about": { name: "Импорт / Экспорт" },
  };

  const accounts = [
    { id: "admin", name: "Администратор", email: "admin@mail.ru", plan: "ADMIN" },
    { id: "head", name: "Руководитель ОП", email: "example@mail.ru" },
    { id: "analyst", name: "Аналитик", email: "analytic@mail.ru", plan: "READ-ONLY" },
    { id: "manager", name: "Менеджер", email: "manager@mail.ru" },
  ];

  return (
    <header className="flex flex-row justify-between items-center relative z-10 w-full p-4 border-4 rounded-xl text-white bg-gray-900/80 backdrop-blur">
      <div className="flex flex-col gap-2">
        <h1 className="text-2xl font-extrabold tracking-widest text-white">Мини-CRM ДДП</h1>
        <MorphicNavBar items={myNavItems} />
      </div>

      <ProfileDropdown 
        accounts={accounts}
        defaultAccountId={currentRole}
        onAccountChange={(acc) => onRoleChange(acc.id)}
      />
    </header>
  );
}