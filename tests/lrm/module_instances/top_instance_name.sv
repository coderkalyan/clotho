// 23.3.1: the instance of a top-level module has the name of the module, so another
// top-level module can reach into it by that name.
module first;
  int n = 10;
endmodule

module second;
  initial #1 $display("first.n=%0d", first.n);
endmodule
