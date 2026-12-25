// 7.8.4: enum indices are ordered by value, not by declaration.
module top;
  typedef enum {HI = 10, LO = 1, MID = 5} level_t;
  int a[level_t];
  level_t k;
  initial begin
    a[HI] = 1;
    a[LO] = 2;
    a[MID] = 3;
    if (a.first(k))
      do $display("%s %0d", k.name(), a[k]); while (a.next(k));
  end
endmodule
