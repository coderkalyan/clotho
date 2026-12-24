// An embedded covergroup can cover local and protected properties.
module top;
  class C;
    local bit l;
    protected bit p;
    covergroup cg;
      cl: coverpoint l { bins b = {1}; }
      cp: coverpoint p { bins b = {1}; }
    endgroup
    function new();
      cg = new;
    endfunction
    function void go();
      l = 1;
      p = 1;
      cg.sample();
    endfunction
  endclass
  C o;
  initial begin
    o = new;
    o.go();
    $display("local=%0.0f protected=%0.0f", o.cg.cl.get_inst_coverage(), o.cg.cp.get_inst_coverage());
  end
endmodule
