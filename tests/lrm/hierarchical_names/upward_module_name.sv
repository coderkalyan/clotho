// 23.8: the module name of a parent reaches each copy's own parent, and instances in it.
module peer #(parameter int ID = 0);
  int k = ID;
endmodule

module leaf;
  int r;
  initial begin
    #1;
    b.i = b.i + 1;
    r = b.p.k;
  end
endmodule

module b #(parameter int ID = 0);
  int i = ID;
  peer #(ID + 5) p();
  leaf l();
endmodule

module top;
  b #(10) x();
  b #(20) y();
  initial begin
    #2;
    $display("parent %0d %0d", x.i, y.i);
    $display("instance in the parent %0d %0d", x.l.r, y.l.r);
  end
endmodule
