// 23.6: an array name inside a path needs its select, even with one instance.
module leaf;
  int v = 1;
endmodule

module top;
  leaf u[0:0]();
  initial begin
    #1;
    $display("%0d", u.v);
  end
endmodule
