// The base covergroup must be in a base class, not in the same class.
module top;
  class C;
    bit x;
    covergroup cg;
      p: coverpoint x { bins one = {1}; }
    endgroup
    covergroup extends cg;
      q: coverpoint x { bins zero = {0}; }
    endgroup
  endclass
endmodule
