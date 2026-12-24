// 13.4.3: a constant function shall not schedule an event for after its return.
// Function and call are on one line, as either may be reported.
module top;
  function int f(); int n; n <= 1; return 2; endfunction localparam int P = f();

  initial $display("done");
endmodule
