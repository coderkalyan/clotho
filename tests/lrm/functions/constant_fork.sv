// 13.4.3: a constant function shall not contain a fork. Function and call are on
// one line, as either may be reported.
module top;
  function int f(); int n; fork n = 1; join_none return 2; endfunction localparam int P = f();

  initial $display("done");
endmodule
