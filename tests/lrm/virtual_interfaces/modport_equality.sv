// Handles with a modport are equal when they represent the same instance,
// whether they were assigned from the instance or from another handle.
interface bus;
  int x = 0;
  modport mon (input x);
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;
  virtual bus.mon m, same, other;

  initial begin
    v = a;
    m = a;
    same = v;
    other = b;
    $display("%b %b %b", m == same, m == other, m == null);
  end
endmodule
