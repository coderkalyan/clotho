// The derived covergroup is sampled by the base's coverage event, once each
// time it occurs.
module top;
  class B;
    bit clk;
    bit x;
    covergroup cg @(posedge clk);
      p: coverpoint x { bins one = {1}; }
    endgroup
    function new();
      cg = new;
    endfunction
  endclass
  class D extends B;
    covergroup extends cg;
      q: coverpoint x { bins one = {1}; }
      twice: coverpoint x { option.at_least = 2; bins one = {1}; }
    endgroup
  endclass
  D d;
  initial begin
    d = new;
    d.x = 1;
    #1 d.clk = 1;
    #1;
    $display("p=%0.0f q=%0.0f", d.cg.p.get_inst_coverage(), d.cg.q.get_inst_coverage());
    $display("twice=%0.0f", d.cg.twice.get_inst_coverage());
  end
endmodule
