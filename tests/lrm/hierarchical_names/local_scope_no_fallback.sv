// 23.8 a: the module has an x of its own, so x.s.m is a downward path from it only.
module full;
  struct { int m; } s = '{5};
endmodule

module empty;
  int other;
endmodule

module child;
  empty x();
  initial begin
    #1;
    $display("%0d", x.s.m);
  end
endmodule

module top;
  full x();
  child c();
endmodule
