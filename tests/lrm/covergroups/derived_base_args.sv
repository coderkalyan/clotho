// The derived covergroup has the base's arguments.
module top;
  class B;
    covergroup cg (int want);
      p: coverpoint want { bins is1 = {1}; }
    endgroup
    function new(int w);
      cg = new(w);
    endfunction
  endclass
  class D extends B;
    covergroup extends cg;
      q: coverpoint want { bins is2 = {2}; }
    endgroup
    function new();
      super.new(2);
    endfunction
  endclass
  D d;
  initial begin
    d = new;
    d.cg.sample();
    $display("p=%0.0f q=%0.0f", d.cg.p.get_inst_coverage(), d.cg.q.get_inst_coverage());
  end
endmodule
