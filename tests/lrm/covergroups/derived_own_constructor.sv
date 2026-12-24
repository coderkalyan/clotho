// A class that extends a covergroup may create it in its own constructor. If
// the base's constructor creates it too, there are two derived instances and
// the variable holds the second: here only the first is sampled, so the type
// coverage is (100 + 0) / 2.
module top;
  class B1;
    bit x;
    covergroup cg;
      p: coverpoint x { bins zero = {0}; }
    endgroup
  endclass
  class D1 extends B1;
    covergroup extends cg;
      q: coverpoint x { bins zero = {0}; }
    endgroup
    function new();
      super.new();
      cg = new;
    endfunction
  endclass
  class B2;
    bit x;
    covergroup cg;
      p: coverpoint x { bins zero = {0}; }
    endgroup
    function new();
      cg = new;
      cg.sample();
    endfunction
  endclass
  class D2 extends B2;
    covergroup extends cg;
      q: coverpoint x { bins zero = {0}; }
    endgroup
    function new();
      super.new();
      cg = new;
    endfunction
  endclass
  D1 d1;
  D2 d2;
  initial begin
    d1 = new;
    d1.cg.sample();
    $display("derived only: p=%0.0f q=%0.0f", d1.cg.p.get_inst_coverage(), d1.cg.q.get_inst_coverage());
    d2 = new;
    $display("both: instance=%0.0f type=%0.0f", d2.cg.get_inst_coverage(), d2.cg.get_coverage());
  end
endmodule
