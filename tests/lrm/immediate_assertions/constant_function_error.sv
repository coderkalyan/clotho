// 13.4.3: $error executed in a constant function call acts at elaboration, so the design is rejected.
module top;
  function automatic int half(int x); if (x % 2 != 0) $error("%0d is odd", x); return x / 2; endfunction localparam int H = half(9);
  initial $display("simulated");
endmodule
