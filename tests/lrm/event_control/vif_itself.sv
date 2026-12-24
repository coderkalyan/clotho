// 25.9: only assignment, == and != are allowed directly on a virtual interface
// variable, so it cannot be an event expression by itself.
interface bus_if;
  int data = 0;
endinterface

module top;
  bus_if a();
  bus_if b();
  virtual bus_if v;

  initial begin
    v = a;
    forever @(v) $display("change at %0d", $time);
  end

  initial #1 v = b;
endmodule
