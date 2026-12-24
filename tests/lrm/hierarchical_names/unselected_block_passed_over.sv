// 27.5, 23.8 a: a block that is not selected makes no scope, so the search goes on upward.
module child;
  if (0) begin : g
    int v = 1;
  end

  initial begin
    #1;
    $display("%0d", g.v);
  end
endmodule

module top;
  if (1) begin : g
    int v = 2;
  end
  child c();
endmodule
