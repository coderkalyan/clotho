// The source instance can be in another module, a generate block or an array.
interface bus;
  int x = 0;
endinterface

module leaf;
  bus b();
endmodule

module top;
  leaf u();
  bus s[3:0] ();
  for (genvar i = 0; i < 2; i++) begin : g
    bus b();
  end
  virtual bus v;

  initial begin
    v = u.b;
    v.x = 1;
    v = g[1].b;
    v.x = 2;
    v = s[2];
    v.x = 3;
    $display("module %0d", u.b.x);
    $display("generate %0d %0d", g[0].b.x, g[1].b.x);
    $display("array %0d %0d %0d %0d", s[3].x, s[2].x, s[1].x, s[0].x);
  end
endmodule
