// 6.9, 6.9.1: the bounds may be equal; the result is a vector of one bit, which
// unlike a scalar can be selected from.
module top;
  logic [5:5] v;
  initial begin
    v[5] = 1'b1;
    $display("%0d %b %b", $bits(v), v, v[5]);
  end
endmodule
