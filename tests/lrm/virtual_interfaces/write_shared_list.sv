// LRM 25.9, 9.4.2. The same for a write made through a virtual interface.
interface bus;
  int a, b;
  function void copy(); b = a; endfunction
endinterface

module reader(bus p);
  int x;
  always @(p.a or p.b) x = p.a + p.b;
endmodule

module writer(bus p);
  always @(p.a or p.b) p.copy();
endmodule

module top;
  bus i(), j(), k();
  virtual bus v, w;
  int x1, x2;

  always @(i.a or i.b) x1 = i.a + i.b;
  always @(i.a or i.b) v.b = v.a;

  always @(j.a or j.b) x2 = j.a + j.b;
  always @(j.a or j.b) w.copy();

  reader r1(k);
  writer wr(k);

  initial begin
    v = i;
    w = j;
    #1 i.b = 7; j.b = 7; k.b = 7;
    #1 i.a = 3; j.a = 3; k.a = 3;
    #1 $display("member through a handle: %0d", x1);
    $display("function through a handle: %0d", x2);
    $display("other instances: %0d", r1.x);
  end
endmodule
