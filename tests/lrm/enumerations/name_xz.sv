// 6.19.5.6: a member is recognized by all its bits, x and z included, never as a wildcard.
module top;
  typedef enum logic [1:0] {ZERO = 2'b00, LOW_X = 2'b0x, LOW_Z = 2'b0z, ALL_X = 'x} e_t;
  e_t v;
  initial begin
    v = LOW_X;
    $display("%b [%s]", v, v.name());
    v = LOW_Z;
    $display("%b [%s]", v, v.name());
    v = ALL_X;
    $display("%b [%s]", v, v.name());
    v = e_t'(2'b01);
    $display("%b [%s]", v, v.name());
    v = e_t'(2'bx0);
    $display("%b [%s]", v, v.name());
  end
endmodule
