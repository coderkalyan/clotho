// 16.3, 13.4.3: an assertion without an else that fails in a constant function call reports $error there.
module top;
  function automatic int positive(int n); assert (n > 0); return n; endfunction localparam int P = positive(0);
  initial $display("simulated");
endmodule
