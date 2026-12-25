// 10.9.2, 6.12.1: the default value is converted to each member's type separately.
module top;
  struct { int i; real r; } s;
  initial begin
    s = '{default:2.5};
    $display("i=%0d exact=%0d", s.i, s.r == 2.5);
  end
endmodule
