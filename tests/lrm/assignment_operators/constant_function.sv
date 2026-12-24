// 13.4.3: a function that assigns within expressions can be evaluated at elaboration.
module top;
  function automatic int msb(int v);
    int n;
    n = 0;
    while ((v >>= 1) != 0) n++;
    return n;
  endfunction
  localparam int L = msb(100);
  logic [L-1:0] x;
  initial $display("L=%0d bits=%0d", L, $bits(x));
endmodule
