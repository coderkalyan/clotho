// 6.19: without a base type the enumeration is an int: 32 bits, signed, 2-state.
module top;
  typedef enum {NEG = -1, ZERO, ONE} e_t;
  e_t v;
  initial begin
    $display("bits %0d", $bits(v));
    $display("initial %0d", v);
    v = NEG;
    $display("negative %0d", v < 0);
    v = e_t'(4'bx0z1);
    $display("two-state %0d", v);
  end
endmodule
