// 7.5.1: new[] may not be the right-hand side of a continuous assignment.
module test;
  int d[];
  assign d = new[3];
  initial #1 $display("%0d", d.size());
endmodule
