// The derived covergroup inherits a coverpoint of a property local to the
// base class, and can add one of a protected property.
module top;
  class B;
    local bit l;
    protected bit x;
    covergroup cg;
      p: coverpoint l { bins one = {1}; }
    endgroup
    function new();
      cg = new;
    endfunction
    function void go();
      l = 1;
      cg.sample();
    endfunction
  endclass
  class D extends B;
    covergroup extends cg;
      q: coverpoint x { bins zero = {0}; }
    endgroup
  endclass
  D d;
  initial begin
    d = new;
    d.go();
    $display("p=%0.0f q=%0.0f", d.cg.p.get_inst_coverage(), d.cg.q.get_inst_coverage());
  end
endmodule
