// A property in a guard is read from the object at each sample.
module top;
  class C;
    bit x;
    bit en;
    covergroup cg;
      one: coverpoint x iff (en) { bins b = {1}; }
    endgroup
    function new();
      cg = new;
    endfunction
  endclass
  C o;
  initial begin
    o = new;
    o.x = 1;
    o.cg.sample();
    $display("en=0: %0.0f", o.cg.one.get_inst_coverage());
    o.en = 1;
    o.cg.sample();
    $display("en=1: %0.0f", o.cg.one.get_inst_coverage());
  end
endmodule
