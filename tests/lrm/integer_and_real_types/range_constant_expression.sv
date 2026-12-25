// 6.9.1: the bounds may be any constant integer expressions.
module top;
  localparam int W = 4;
  function automatic int twice(int x);
    return 2 * x;
  endfunction
  logic [twice(W)-1:W] v;
  initial begin
    v = 4'b1001;
    $display("%0d %b %b %b", $bits(v), v[7], v[5], v[4]);
  end
endmodule
