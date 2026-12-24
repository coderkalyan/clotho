// A handle with a modport accepts an instance or a handle without one, and
// the same modport of an instance.
interface bus;
  int x = 0;
  modport mon (input x);
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;
  virtual bus.mon m;

  initial begin
    a.x = 1;
    b.x = 2;
    m = a;
    $display("instance %0d", m.x);
    v = b;
    m = v;
    $display("handle %0d", m.x);
    m = a.mon;
    $display("modport %0d", m.x);
  end
endmodule
