// 6.19: a vector base may be wider than 64 bits; every bit counts in the increment and the
// methods. The low 64 bits of BIG and of both values that are no member are those of ZERO.
module top;
  typedef enum logic [99:0] {ZERO, LOW = 100'hFFFF_FFFF_FFFF_FFFF, BIG} e_t;
  e_t v;
  initial begin
    v = BIG;
    $display("big %h [%s]", v, v.name());
    v = v.next();
    $display("after big %h [%s]", v, v.name());
    v = e_t'(100'h2_0000_0000_0000_0000);
    $display("known %h [%s] %h", v, v.name(), v.next());
    v = e_t'({4'bxxxx, 96'd0});
    $display("x %h [%s]", v, v.name());
  end
endmodule
