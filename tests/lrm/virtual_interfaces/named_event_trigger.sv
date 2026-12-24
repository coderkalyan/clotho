// Triggering a named event through a handle triggers that of one instance.
interface bus;
  event e;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;

  initial @(a.e) $display("a at %0d", $time);
  initial @(b.e) $display("b at %0d", $time);

  initial begin
    v = b;
    #1 -> v.e;
    #1 v = a;
    ->> v.e;
  end
endmodule
