// Waiting for a named event, and reading its triggered state, through a handle.
interface bus;
  event e;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;

  initial #5 -> a.e;
  initial #10 -> b.e;

  initial begin
    v = b;
    @(v.e) $display("event %0d", $time);
    wait (v.e.triggered) $display("triggered %0d", $time);
    v = a;
    $display("other %b", v.e.triggered);
  end
endmodule
