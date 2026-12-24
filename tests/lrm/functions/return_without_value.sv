// 13.4.1: a return in a nonvoid function shall have an expression, even when the
// function name has been assigned.
module top;
  function int f();
    f = 1;
    return;
  endfunction

  initial $display("done");
endmodule
