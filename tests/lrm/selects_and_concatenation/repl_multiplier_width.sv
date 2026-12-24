// 11.6.1, Table 11-21: the multiplier is self-determined, so this 2-bit sum
// is 1, not 5.
module t;
  logic [7:0] r;
  initial begin
    r = {(2'd3 + 2'd2){1'b1}};
    $display("%b", r);
  end
endmodule
