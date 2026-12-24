// A clocking event with iff samples only when the condition holds at the edge.
module top;
  bit clk, en;
  bit x;
  covergroup cg @(posedge clk iff en);
    one: coverpoint x { bins b = {1}; }
  endgroup
  cg c = new;
  initial begin
    x = 1;
    #1 clk = 1;
    #1 $display("en=0: %0.0f", c.one.get_inst_coverage());
    clk = 0;
    en = 1;
    #1 clk = 1;
    #1 $display("en=1: %0.0f", c.one.get_inst_coverage());
  end
endmodule
