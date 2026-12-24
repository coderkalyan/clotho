// 23.8 a: a scope is looked up in the current scope before the current scope's own name.
module top;
  initial begin : b
    int v;
    v = 1;
    begin : b
      int v;
      v = 2;
    end
    $display("b.v %0d", b.v);
    $display("top.b.v %0d", top.b.v);
  end
endmodule
