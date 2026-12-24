// An option of the derived covergroup that is a default for coverpoints (19.7)
// is the default for the inherited ones too.
module top;
  class B;
    bit x;
    covergroup cg;
      option.at_least = 1;
      p: coverpoint x { bins one = {1}; }
    endgroup
    function new();
      cg = new;
    endfunction
  endclass
  class D extends B;
    covergroup extends cg;
      option.at_least = 2;
    endgroup
  endclass
  D d;
  initial begin
    d = new;
    d.x = 1;
    d.cg.sample();
    $display("once: p=%0.0f", d.cg.p.get_inst_coverage());
    d.cg.sample();
    $display("twice: p=%0.0f", d.cg.p.get_inst_coverage());
  end
endmodule
