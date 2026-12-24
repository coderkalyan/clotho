// A block event on C::go occurs when C's method executes, not when a call
// through a C handle executes an override of it.
module top;
  bit [1:0] x;
  class C;
    virtual function void go();
      x = 3;
    endfunction
  endclass
  class Overrides extends C;
    virtual function void go();
      x = 0;
    endfunction
  endclass
  class Inherits extends C;
  endclass
  covergroup cg @@(begin C::go);
    is1: coverpoint x { bins b = {1}; }
    is2: coverpoint x { bins b = {2}; }
  endgroup
  cg c = new;
  Overrides d;
  Inherits e;
  C h;
  initial begin
    d = new;
    e = new;
    h = d;
    x = 1;
    h.go();
    h = e;
    x = 2;
    h.go();
    $display("overridden: %0.0f", c.is1.get_inst_coverage());
    $display("inherited: %0.0f", c.is2.get_inst_coverage());
  end
endmodule
