// 13.4.3: a parameter used in a constant function shall be defined before the call,
// not only before the function. All is on one line, as the call or the use of B
// may be reported.
module top;
  localparam int A = f(); localparam int B = 3; function int f(); return B; endfunction

  initial $display("done");
endmodule
