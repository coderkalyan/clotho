// 23.8 b: the search starts in the scope of the instantiation, then its enclosing scopes.
module leaf #(parameter int ID = 0);
  int v = ID;
endmodule

module child;
  initial begin
    #1;
    $display("in the generate block %0d", x.v);
    $display("in the module %0d", y.v);
  end
endmodule

module top;
  leaf #(1) x();
  leaf #(2) y();
  if (1) begin : g
    leaf #(3) x();
    child c();
  end
endmodule
