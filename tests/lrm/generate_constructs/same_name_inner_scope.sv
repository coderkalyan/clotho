// 27.5: block names conflict only within one scope, so a nested block can repeat the outer name.
module top;
  if (1) begin : g
    int w = 2;
    if (1) begin : g
      int v = 1;
    end
  end
  initial $display("%0d %0d", g.w, g.g.v);
endmodule
