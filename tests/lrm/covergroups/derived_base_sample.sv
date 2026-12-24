// The derived covergroup has the base's sample() and can cover its formals.
module top;
  class B;
    covergroup cg with function sample(int v);
      p: coverpoint v { bins is1 = {1}; }
    endgroup
    function new();
      cg = new;
    endfunction
  endclass
  class D extends B;
    covergroup extends cg;
      q: coverpoint v { bins is2 = {2}; }
    endgroup
  endclass
  D d;
  initial begin
    d = new;
    d.cg.sample(2);
    $display("p=%0.0f q=%0.0f", d.cg.p.get_inst_coverage(), d.cg.q.get_inst_coverage());
  end
endmodule
