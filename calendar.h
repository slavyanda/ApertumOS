// Display months in the century supported by the two-digit CMOS date.
// Jan 1, 2000 was a Saturday. The first column of the grid is Monday.
static int monthLength(int month) {
  static const int days[]={31,28,31,30,31,30,31,31,30,31,30,31};
  return days[month%12]+(month%12==1 && month/12%4==0);
}
static int firstWeekday(int month) {
  int years=month/12;
  int days=5+365*years+(years+3)/4;
  for (int i=years*12;i<month;i++) days+=monthLength(i);
  return days%7;
}
