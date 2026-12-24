// An interface port, with or without a modport, can be the source of a handle.
interface bus;
  int x = 0;
  modport drv (output x);
endinterface

module user (bus p, bus.drv q);
  virtual bus v;
  virtual bus.drv m;

  initial begin
    v = p;
    v.x = 1;
    m = q;
    m.x = 2;
  end
endmodule

module top;
  bus a();
  bus b();
  user u(a, b);

  initial #1 $display("%0d %0d", a.x, b.x);
endmodule
