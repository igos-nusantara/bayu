tailwind.config = {
  darkMode: ['class', '[data-theme="dark"]'],
  theme: {
    extend: {
      fontFamily: {
        ui: ['Inter', 'system-ui', 'sans-serif'],
        mono: ['JetBrains Mono', 'ui-monospace', 'monospace'],
      },
      colors: {
        pit: {
          light: {
            window: '#F5F6FA',
            sidebar: '#F7F8FA',
            card: '#FFFFFF',
            field: '#EFF0F3',
            hover: '#E9EAEE',
            selected: '#E2E4E9',
            primary: '#17191D',
            secondary: '#6B7280',
            tertiary: '#9BA1AC',
            border: '#E1E4E9',
            divider: '#ECEEF1',
            track: '#D6D8DE',
            accent: '#3385FF',
            accentHover: '#2B73E6',
            accentSoft: '#E8F1FF',
            success: '#2FB457',
            warning: '#F0A030',
            danger: '#E8453C',
            caution: '#C2501E',
          },
          dark: {
            window: '#1B1B1D',
            sidebar: '#222224',
            card: '#2C2C2E',
            field: '#3A3A3C',
            hover: '#3A3A3C',
            selected: '#3F3F43',
            primary: '#F2F2F5',
            secondary: '#9D9DA5',
            tertiary: '#76767C',
            border: '#3A3A3C',
            divider: '#343436',
            track: '#4A4A4E',
            accent: '#0A84FF',
            accentHover: '#2B95FF',
            accentSoft: '#15345C',
            success: '#2FB457',
            warning: '#F0A030',
            danger: '#FF453A',
            caution: '#FF9F6A',
          },
          tile: {
            blue: '#2D7CF6',
            indigo: '#5B5BE6',
            cyan: '#17B8CE',
            green: '#2FB457',
            orange: '#F0893A',
            red: '#F0555E',
            pink: '#D858C8',
            purple: '#7B61FF',
            gray: '#7A818C',
          }
        }
      }
    }
  }
};
