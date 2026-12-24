// 13.4.1: no object inside the function scope may have the function's name.
module top;
  function int f(); int f; endfunction

  initial $display("done");
endmodule
