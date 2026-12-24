// 23.3.1: every module that is never instantiated is a top-level module and is
// instantiated once.
module first;
  int n = 10;
  initial begin
    #1 n = n + 1;
    $display("first: n=%0d", n);
  end
endmodule

module second;
  int n = 20;
  initial begin
    #2 n = n + 1;
    $display("second: n=%0d", n);
  end
endmodule
