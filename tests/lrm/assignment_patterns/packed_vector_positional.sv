// 10.9.1: a pattern for a vector gives one expression per bit, leftmost first.
module top;
  logic [3:0] v;
  initial begin
    v = '{1'b1, 1'b0, 1'b1, 1'b1};
    $display("%b", v);
  end
endmodule
