// 23.9: an instance name takes precedence over a module name.
module leaf;
  int v = 2;
endmodule

module x;
  int v = 1;
  leaf x();
  initial begin
    #1;
    $display("%0d", x.v);
  end
endmodule

module top;
  x u();
endmodule
