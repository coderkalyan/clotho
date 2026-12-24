// A modport can be selected from a handle: v.mon is the view of the instance v
// represents, and null if v is null.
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
    v = b;
    m = v.mon;
    $display("instance %0d", m.x);
    v = null;
    m = v.mon;
    $display("null %b", m == null);
  end
endmodule
