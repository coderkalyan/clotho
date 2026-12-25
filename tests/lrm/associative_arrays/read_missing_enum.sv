// 7.8.6, Table 7-1: a nonexistent enum entry reads as the value for the base
// type, which need not be a member of the enumeration.
module top;
  typedef enum {LO = 5, HI = 6} level_t;
  level_t a[int];
  level_t v;
  initial begin
    v = a[1];
    $display("%0d", v);
  end
endmodule
