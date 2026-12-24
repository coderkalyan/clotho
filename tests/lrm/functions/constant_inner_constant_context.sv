// 13.4.3: a constant function shall not call a constant function where a constant
// expression is required. All is on one line, as f or its call may be reported.
module top;
  function int g(); return 3; endfunction

  function int f(); localparam int K = g(); return K; endfunction localparam int P = f();

  initial $display("done");
endmodule
