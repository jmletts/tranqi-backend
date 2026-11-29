export interface TransitStep {
  action: 'board' | 'transfer' | 'arrive';
  stopName: string;
  instruction: string;
  timeEstimate?: string;
}

export interface TransitBus {
  busNumber: string;
  lineName: string;
  fromStop: string;
  toStop: string;
  stopsCount: number;
  durationMin: number;
}

export interface TransitRouteOption {
  id: string;
  tag: string;
  totalTimeMinutes: number;
  totalFare: number;
  title: string;
  transportsCount: number;
  buses: TransitBus[];
  steps: TransitStep[];
}

export interface TransitStop {
  id: string;
  name: string;
}

export const POPULAR_STOPS: TransitStop[] = [
  { id: '1', name: 'Paradero San Jerónimo' },
  { id: '2', name: 'Plaza San Francisco' },
  { id: '3', name: 'Paradero Ttio' },
  { id: '4', name: 'Paradero Magisterio' },
  { id: '5', name: 'Paradero Huancaro' },
  { id: '6', name: 'Plaza de Armas' },
];

export function calculateTransitRoutes(origin: string, destination: string): TransitRouteOption[] {
  const from = origin.trim() || 'Paradero San Jerónimo';
  const to = destination.trim() || 'Plaza San Francisco';

  return [
    {
      id: 'opt-direct',
      tag: 'MÁS RÁPIDA',
      totalTimeMinutes: 28,
      totalFare: 1.5,
      title: 'Ruta Expreso Directo',
      transportsCount: 1,
      buses: [
        {
          busNumber: 'RT-104',
          lineName: 'Línea Expreso Zonal',
          fromStop: from,
          toStop: to,
          stopsCount: 7,
          durationMin: 24,
        },
      ],
      steps: [
        {
          action: 'board',
          stopName: from,
          instruction: 'Aborda la unidad RT-104 en dirección a ' + to,
          timeEstimate: '08:15 AM',
        },
        {
          action: 'arrive',
          stopName: to,
          instruction: 'Desciende en tu destino final',
          timeEstimate: '08:43 AM',
        },
      ],
    },
    {
      id: 'opt-alt',
      tag: 'ECONÓMICA',
      totalTimeMinutes: 35,
      totalFare: 2.0,
      title: 'Ruta con Transbordo Rápido',
      transportsCount: 2,
      buses: [
        {
          busNumber: 'C-02',
          lineName: 'Línea Urbana Troncal',
          fromStop: from,
          toStop: 'Paradero Magisterio',
          stopsCount: 4,
          durationMin: 14,
        },
        {
          busNumber: 'A-15',
          lineName: 'Alimentador Centro',
          fromStop: 'Paradero Magisterio',
          toStop: to,
          stopsCount: 5,
          durationMin: 16,
        },
      ],
      steps: [
        {
          action: 'board',
          stopName: from,
          instruction: 'Aborda el bus C-02 en ' + from,
          timeEstimate: '08:18 AM',
        },
        {
          action: 'transfer',
          stopName: 'Paradero Magisterio',
          instruction: 'Transborda al alimentador A-15',
          timeEstimate: '08:32 AM',
        },
        {
          action: 'arrive',
          stopName: to,
          instruction: 'Llegada a ' + to,
          timeEstimate: '08:53 AM',
        },
      ],
    },
  ];
}
