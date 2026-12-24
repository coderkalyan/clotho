// A member of one element of a nested instance array is reached through a handle.
interface inner;
  logic x = 0;
endinterface

interface outer;
  inner ch[2] ();
endinterface

module top;
  outer a();
  outer b();
  virtual outer v;

  initial begin
    v = b;
    v.ch[1].x = 1;
    $display("%b %b %b", v.ch[0].x, v.ch[1].x, a.ch[1].x);
  end
endmodule
