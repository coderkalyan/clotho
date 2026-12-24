// 23.7 a: the nearest s is a variable, so s.x is its member although an outer s is a scope.
module leaf;
  int x = 1;
endmodule

module top;
  leaf s();

  initial begin : inner
    struct { int x; } s;
    s.x = 2;
    #1;
    $display("member %0d", s.x);
    $display("instance %0d", top.s.x);
  end
endmodule
