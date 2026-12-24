// 23.9: a path can start with the name of the module it stands in.
module m #(parameter int ID = 0);
  int v = ID;
  int r;
  initial #1 r = m.v + 1;
endmodule

module top;
  m #(10) a();
  m #(20) b();
  initial begin
    #2;
    $display("a %0d", a.r);
    $display("b %0d", b.r);
  end
endmodule
