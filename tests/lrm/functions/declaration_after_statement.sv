// 6.21: declarations shall precede the statements. The function is on one line, as
// a parser may report the declaration or what follows it.
module top;
  int x;

  function void f(); x = 1; int n; n = 2; endfunction

  initial $display("done");
endmodule
