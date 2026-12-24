// 23.6: u is not an instance array, so it has no legal index values, not even 0.
module leaf;
  int v = 1;
endmodule

module top;
  leaf u();
  initial begin
    #1;
    $display("%0d", u[0].v);
  end
endmodule
