// A member of a nested instance is reached through a handle.
interface inner;
  logic x = 0;
endinterface

interface outer;
  inner sub();
endinterface

module top;
  outer a();
  outer b();
  virtual outer v;

  initial begin
    v = b;
    v.sub.x = 1;
    $display("%b %b %b", v.sub.x, a.sub.x, b.sub.x);
  end
endmodule
