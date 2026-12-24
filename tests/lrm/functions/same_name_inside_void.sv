// 13.4.1: the rule holds for a void function, which has no implicit variable for
// the declaration to collide with.
module top;
  function void f(); int f; endfunction

  initial $display("done");
endmodule
