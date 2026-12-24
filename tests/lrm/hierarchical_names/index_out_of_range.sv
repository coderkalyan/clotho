// 23.6: an instance select shall be one of the legal index values.
module leaf;
  int v = 1;
endmodule

module top;
  leaf u[0:2]();
  initial begin
    #1;
    $display("%0d", u[3].v);
  end
endmodule
