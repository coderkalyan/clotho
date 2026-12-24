// A clocking event can name an argument: each instance is clocked by its own
// actual, not by an outer variable of the same name.
module top;
  bit clk;
  bit clks [3];
  bit x;
  covergroup cg (ref bit clk) @(posedge clk);
    once: coverpoint x { bins b = {1}; }
    twice: coverpoint x { option.at_least = 2; bins b = {1}; }
  endgroup
  cg c [3];
  initial begin
    foreach (c[i]) c[i] = new(clks[i]);
    x = 1;
    #1 clk = 1;
    #1 $display("clk:     %0.0f %0.0f %0.0f", c[0].once.get_inst_coverage(),
                c[1].once.get_inst_coverage(), c[2].once.get_inst_coverage());
    #1 clks[0] = 1;
    #1 $display("clks[0]: %0.0f %0.0f %0.0f", c[0].once.get_inst_coverage(),
                c[1].once.get_inst_coverage(), c[2].once.get_inst_coverage());
    #1 clks[1] = 1;
    #1 $display("clks[1]: %0.0f %0.0f %0.0f", c[0].once.get_inst_coverage(),
                c[1].once.get_inst_coverage(), c[2].once.get_inst_coverage());
    #1 clks[2] = 1;
    #1 $display("clks[2]: %0.0f %0.0f %0.0f", c[0].once.get_inst_coverage(),
                c[1].once.get_inst_coverage(), c[2].once.get_inst_coverage());
    $display("twice:   %0.0f %0.0f %0.0f", c[0].twice.get_inst_coverage(),
             c[1].twice.get_inst_coverage(), c[2].twice.get_inst_coverage());
  end
endmodule
