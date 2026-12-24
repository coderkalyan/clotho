// 11.4.3, Table 11-4, Table 11-21: a signed one-bit 1 is -1 and an unsigned one
// is 1, as a base and as an exponent, also where the result has one bit.
module test;
  logic signed       s1 = 1'sb1;
  logic              u1 = 1'b1, u0 = 1'b0;
  logic        [1:0] e3 = 2'd3, e2 = 2'd2;
  logic        [3:0] r;
  initial begin
    r = s1 ** e3;
    $display("1'sb1 ** 3 = %h", r);
    r = s1 ** e2;
    $display("1'sb1 ** 2 = %h", r);
    r = u1 ** e3;
    $display("1'b1 ** 3 = %h", r);
    $display("one bit: 1'b0 ** 1'b0 = %b", u0 ** u0);
    $display("one bit: 1'b0 ** 1'b1 = %b", u0 ** u1);
    $display("one bit: 1'b0 ** 1'sb1 = %b", u0 ** s1);
    $display("one bit: 1'sb1 ** 1'sb1 = %b", s1 ** s1);
  end
endmodule
