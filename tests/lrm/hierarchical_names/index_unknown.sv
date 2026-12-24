// 23.6: x is not one of the legal index values, and does not stand for 0.
module leaf;
  int v = 1;
endmodule

module top;
  leaf u[0:2]();
  initial begin
    #1;
    $display("%0d", u[1'bx].v);
  end
endmodule
