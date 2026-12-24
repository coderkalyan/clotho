// 11.4.13 with 13.4.3: a real tolerance around an integral A is truncated at elaboration too.
module top;
  function automatic logic [4:0] absolute_sweep();
    logic [4:0] r = 0;
    for (int x = 5; x <= 9; x++) r = {r[3:0], x inside {[7 +/- 1.75]}};
    return r;
  endfunction
  localparam logic [4:0] ABSOLUTE = absolute_sweep();
  initial $display("absolute tolerance %b", ABSOLUTE);
endmodule
