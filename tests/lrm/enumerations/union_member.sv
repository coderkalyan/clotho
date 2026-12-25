// 6.19.3, 7.3.1: an enumeration in a packed union takes the value written through another
// member, whether it is one of the enumeration's or not.
module top;
  typedef enum bit [1:0] {A, B, C} e_t;
  union packed {
    e_t e;
    bit [1:0] raw;
  } u;
  initial begin
    u.raw = 2'd2;
    $display("%0d [%s]", u.e, u.e.name());
    u.raw = 2'd3;
    $display("%0d [%s]", u.e, u.e.name());
  end
endmodule
