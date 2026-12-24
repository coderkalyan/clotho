// 13.4.4: a function that spawns a process may be called, here as an operand,
// from a process forked in an initial procedure and from an always procedure.
module top;
  bit go;

  function bit start();
    fork
      #1 $display("%0d background", $time);
    join_none
    return 1;
  endfunction

  initial
    fork
      if (start()) $display("%0d forked process", $time);
    join_none

  initial #5 go = 1;

  always @(go) if (start()) $display("%0d always", $time);
endmodule
