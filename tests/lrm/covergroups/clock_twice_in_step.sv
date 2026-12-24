// A clocking event that occurs twice in a time step samples twice, also when
// a function causes it.
module top;
  bit clk;
  bit x;
  covergroup cg @(posedge clk);
    twice: coverpoint x { option.at_least = 2; bins b = {1}; }
    thrice: coverpoint x { option.at_least = 3; bins b = {1}; }
  endgroup
  class C;
    bit clk;
    bit y;
    covergroup cg @(posedge clk);
      twice: coverpoint y { option.at_least = 2; bins b = {1}; }
      thrice: coverpoint y { option.at_least = 3; bins b = {1}; }
    endgroup
    function new();
      cg = new;
    endfunction
    function void go();
      y = 1;
      clk = 1;
      clk = 0;
    endfunction
  endclass
  cg c = new;
  C o;
  initial begin
    o = new;
    x = 1;
    #1;
    clk = 1;
    clk = 0;
    clk = 1;
    #1;
    o.go();
    o.go();
    #1;
    $display("variable: twice=%0.0f thrice=%0.0f", c.twice.get_inst_coverage(),
             c.thrice.get_inst_coverage());
    $display("method:   twice=%0.0f thrice=%0.0f", o.cg.twice.get_inst_coverage(),
             o.cg.thrice.get_inst_coverage());
  end
endmodule
