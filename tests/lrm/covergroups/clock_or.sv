// A clocking event with or samples on each of its events: the second edge
// counts although the first signal is still 1.
module top;
  bit a, b;
  bit x;
  covergroup cg @(posedge a or posedge b);
    twice: coverpoint x { option.at_least = 2; bins one = {1}; }
    thrice: coverpoint x { option.at_least = 3; bins one = {1}; }
  endgroup
  cg c = new;
  initial begin
    x = 1;
    #1 a = 1;
    #1 b = 1;
    #1 $display("twice=%0.0f thrice=%0.0f", c.twice.get_inst_coverage(), c.thrice.get_inst_coverage());
  end
endmodule
