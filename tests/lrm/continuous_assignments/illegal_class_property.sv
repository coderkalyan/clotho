// A non-static class property cannot be written by a continuous assignment.
module top;
  class C;
    logic x;
  endclass
  C c = new;
  logic a;
  assign c.x = a;
endmodule
