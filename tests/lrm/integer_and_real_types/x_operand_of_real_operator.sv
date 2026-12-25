// 11.8.2, 6.12.1: an integral operand of a real arithmetic operator is converted first,
// with its x and z bits as 0, so the operator sees no x. && converts nothing.
module top;
  real        r;
  logic [3:0] v;
  initial begin
    r = 1.0;
    v = 4'b100x;
    $display("sum %.1f", r + v);
    v = 4'bxxxx;
    $display("and %b", r && v);
  end
endmodule
