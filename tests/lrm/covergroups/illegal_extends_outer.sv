// The base covergroup must be in a base class, not in a scope around it.
module top;
  bit x;
  covergroup cg;
    p: coverpoint x { bins one = {1}; }
  endgroup
  class B;
    bit y;
  endclass
  class D extends B;
    covergroup extends cg;
      q: coverpoint y { bins zero = {0}; }
    endgroup
  endclass
endmodule
