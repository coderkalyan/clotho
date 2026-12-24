// Only references to objects outside the interface body bar it from a virtual
// interface declaration; a hierarchical name into the body does not.
interface inner;
  logic x = 0;
endinterface

interface outer;
  wire y;
  inner sub();
  assign y = sub.x;
endinterface

module top;
  outer a();
  outer b();
  virtual outer v;

  initial begin
    v = b;
    b.sub.x = 1;
    #1 $display("%b %b", v.y, a.y);
  end
endmodule
