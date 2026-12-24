// 23.6: names of an unnamed generate block are visible in the hierarchy it instantiates.
module leaf;
  int v = 6;
endmodule

module probe;
  initial begin
    #1;
    $display("%0d", sibling.v);
  end
endmodule

module top;
  if (1) begin
    leaf sibling();
    probe p();
  end
endmodule
