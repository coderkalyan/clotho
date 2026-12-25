// A derived covergroup cannot add coverage of a property local to the base.
module top;
  class B;
    local bit x;
    covergroup cg;
      p: coverpoint x { bins one = {1}; }
    endgroup
    function new();
      cg = new;
    endfunction
  endclass
  class D extends B;
    covergroup extends cg;
      q: coverpoint x { bins zero = {0}; }
    endgroup
  endclass
endmodule
