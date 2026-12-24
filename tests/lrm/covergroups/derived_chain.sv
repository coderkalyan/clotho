// A derived covergroup can be the base of another.
module top;
  class A;
    bit x;
    covergroup cg;
      p: coverpoint x { bins one = {1}; }
    endgroup
    function new();
      cg = new;
    endfunction
  endclass
  class B extends A;
    covergroup extends cg;
      q: coverpoint x { bins one = {1}; }
    endgroup
  endclass
  class C extends B;
    covergroup extends cg;
      r: coverpoint x { bins one = {1}; }
    endgroup
  endclass
  C c;
  initial begin
    c = new;
    c.x = 1;
    c.cg.sample();
    $display("p=%0.0f q=%0.0f r=%0.0f", c.cg.p.get_inst_coverage(), c.cg.q.get_inst_coverage(),
             c.cg.r.get_inst_coverage());
  end
endmodule
