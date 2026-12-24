// An option of the base that is not overridden applies to the derived
// covergroup, coverpoints it adds included.
module top;
  class B;
    bit x;
    covergroup cg;
      option.at_least = 2;
      p: coverpoint x { bins one = {1}; }
    endgroup
    function new();
      cg = new;
    endfunction
  endclass
  class D extends B;
    covergroup extends cg;
      q: coverpoint x { bins one = {1}; }
    endgroup
  endclass
  D d;
  initial begin
    d = new;
    d.x = 1;
    d.cg.sample();
    $display("once: q=%0.0f", d.cg.q.get_inst_coverage());
    d.cg.sample();
    $display("twice: q=%0.0f", d.cg.q.get_inst_coverage());
  end
endmodule
