// 13.4.3: a constant function shall not call a system function that constant
// expressions do not allow. Function and call are on one line, as either may be
// reported.
module top;
  function int f(); return $urandom(); endfunction localparam int P = f();

  initial $display("done");
endmodule
