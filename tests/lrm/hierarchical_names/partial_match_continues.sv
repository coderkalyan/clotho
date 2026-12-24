// 23.8 b: the x of mid has no s, so the search goes on to the x of top.
module full;
  struct { int m; } s = '{5};
endmodule

module empty;
  int other;
endmodule

module child;
  initial begin
    #1;
    $display("%0d", x.s.m);
  end
endmodule

module mid;
  empty x();
  child c();
endmodule

module top;
  full x();
  mid m();
endmodule
