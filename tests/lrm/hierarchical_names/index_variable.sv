// 23.6: an instance select shall be a constant expression.
module leaf;
  int v = 1;
endmodule

module top;
  int i = 2;
  leaf u[0:2]();
  initial begin
    #1;
    $display("%0d", u[i].v);
  end
endmodule
