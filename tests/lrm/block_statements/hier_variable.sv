// Variables of named blocks are read and written by hierarchical name. Blocks of
// the same name in different scopes are different blocks.
module m;
  initial begin : a
    int v;
    v = 1;
    fork : c
      int v;
      v = 2;
    join
    #2 $display("a.v=%0d a.c.v=%0d", v, c.v);
  end
  initial begin : b
    int v;
    v = 3;
    fork : c
      int v;
      v = 4;
    join
  end
  initial begin
    #1 $display("%0d %0d %0d %0d", a.v, a.c.v, m.b.v, m.b.c.v);
    a.v = 10;
    m.a.c.v = 20;
  end
endmodule
