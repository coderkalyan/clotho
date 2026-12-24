// 13.4.3, 20.10.1: a severity task on a path not taken neither bars a constant function nor reports.
module top;
  function automatic int half(int x);
    if (x % 2 != 0) $fatal(1, "%0d is odd", x);
    return x / 2;
  endfunction
  localparam int H = half(10);
  initial $display("H=%0d", H);
endmodule
