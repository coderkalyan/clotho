// 11.4.12, 6.11.2: each operand of a concatenation target converts its own
// bits; x and z become 0 only in the 2-state ones.
module t;
  bit   b1, b0;
  logic l1, l0;
  initial begin
    {b1, l1, b0, l0} = 4'bxxzz;
    $display("%b %b %b %b", b1, l1, b0, l0);
  end
endmodule
