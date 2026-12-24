// 23.9: levels are searched in turn, so the module n above comes before a farther instance n.
module leaf;
  initial begin
    #1;
    $display("%0d", n.v);
  end
endmodule

module n;
  int v = 1;
  leaf l();
endmodule

module other;
  int v = 2;
endmodule

module top;
  n a();
  other n();
endmodule
