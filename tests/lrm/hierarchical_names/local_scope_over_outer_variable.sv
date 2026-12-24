// 23.7 b: the nearest s is a block, so s.x is a path although an outer s has a member x.
module top;
  struct { int x; } s = '{1};

  initial begin : outer
    begin : s
      int x;
      x = 2;
    end
    $display("%0d", s.x);
  end
endmodule
