// In an embedded covergroup a formal hides a property of the same name, and
// this reaches the property.
module top;
  class C;
    int x;
    covergroup cg (int x);
      prop1: coverpoint this.x { bins b = {1}; }
      arg2: coverpoint x { bins b = {2}; }
    endgroup
    function new();
      cg = new(2);
    endfunction
  endclass
  C o;
  initial begin
    o = new;
    o.x = 1;
    o.cg.sample();
    $display("prop1=%0.0f arg2=%0.0f", o.cg.prop1.get_inst_coverage(), o.cg.arg2.get_inst_coverage());
  end
endmodule
