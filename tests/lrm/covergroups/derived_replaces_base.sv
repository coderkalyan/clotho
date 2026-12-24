// The derived covergroup's instance replaces the base's: the name in the base
// class's constructor and methods refers to it too.
module top;
  class B;
    bit x;
    covergroup cg;
      p: coverpoint x { bins one = {1}; }
    endgroup
    function new();
      cg = new;
    endfunction
    function void take();
      cg.sample();
    endfunction
    function real total();
      return cg.get_inst_coverage();
    endfunction
  endclass
  class D extends B;
    covergroup extends cg;
      q: coverpoint x { bins zero = {0}; }
    endgroup : cg
    function new();
      super.new();
    endfunction
  endclass
  D d;
  initial begin
    d = new;
    d.take();
    $display("q=%0.0f", d.cg.q.get_inst_coverage());
    $display("seen by base method: %0.0f", d.total());
  end
endmodule
