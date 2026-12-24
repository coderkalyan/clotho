// 13.4.1: no other object in the scope of the function may have its name. Both
// declarations are on one line, as either may be reported.
module top;
  function int f(); return 1; endfunction int f;

  initial $display("done");
endmodule
