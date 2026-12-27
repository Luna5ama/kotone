import { createDarkTheme, createLightTheme } from "@fluentui/react-components";

const copper = {
  10: "#230f05", 20: "#381909", 30: "#51230d", 40: "#682e10",
  50: "#7b3713", 60: "#8a4015", 70: "#98481a", 80: "#a94f17",
  90: "#be6227", 100: "#d4783b", 110: "#e18a47", 120: "#efa15e",
  130: "#ffb774", 140: "#ffce9b", 150: "#ffe1bf", 160: "#fff0df",
};

const shared = {
  fontFamilyBase: '"Segoe UI Variable Text", "Segoe UI", "Microsoft YaHei UI", sans-serif',
  borderRadiusMedium: "6px",
  borderRadiusLarge: "9px",
};

export const darkTheme = {
  ...createDarkTheme(copper), ...shared,
  colorBrandBackground: "#f6ad69",
  colorBrandBackgroundHover: "#ffc181",
  colorBrandBackgroundPressed: "#eb9853",
  colorBrandForeground1: "#ffb674",
  colorBrandForeground2: "#ffc688",
  colorBrandStroke1: "#ffb674",
  colorNeutralForegroundOnBrand: "#2a190c",
  colorNeutralForeground1: "#f7f4ed",
  colorNeutralForeground2: "#dcd9d2",
  colorNeutralForeground3: "#b3b0a9",
  colorNeutralForeground4: "#98958e",
  colorNeutralBackground1: "#252524",
  colorNeutralBackground2: "#181817",
  colorNeutralBackground3: "#302f2d",
  colorNeutralBackground4: "#373532",
  colorNeutralBackground1Hover: "#32312e",
  colorNeutralBackground1Pressed: "#413e39",
  colorNeutralStroke1: "#494844",
  colorNeutralStroke2: "#3b3a37",
  colorNeutralStrokeAccessible: "#76736b",
  colorSubtleBackgroundHover: "#ffffff0e",
  colorSubtleBackgroundPressed: "#ffffff18",
};
export const lightTheme = {
  ...createLightTheme(copper), ...shared,
  colorNeutralForeground1: "#24231f",
  colorNeutralForeground2: "#4a4842",
  colorNeutralForeground3: "#6c685f",
  colorNeutralForeground4: "#79756c",
  colorNeutralBackground1: "#fffefa",
  colorNeutralBackground2: "#f1f0ec",
  colorNeutralBackground3: "#ebe9e3",
  colorNeutralBackground4: "#e1dfd8",
  colorNeutralBackground1Hover: "#f1eee8",
  colorNeutralBackground1Pressed: "#e8e4dd",
  colorNeutralStroke1: "#c9c5bb",
  colorNeutralStroke2: "#dbd8ce",
  colorNeutralStrokeAccessible: "#918c80",
  colorSubtleBackgroundHover: "#3824160c",
  colorSubtleBackgroundPressed: "#38241618",
};
