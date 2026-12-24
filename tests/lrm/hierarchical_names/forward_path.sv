// 6.21, 23.7: only a simple name has to follow the declaration it refers to.
module leaf;
  int v = 2;
endmodule

module top;
  initial begin
    #1;
    $display("variable %0d", top.v);
    $display("instance %0d", u.v);
    $display("generate block %0d", g.v);
  end

  int v = 1;
  leaf u();
  if (1) begin : g
    int v = 3;
  end
endmodule
