// The default sampled value of a clocking block input is the default of its type, not
// the initial value of the clocking signal.
module top;
  bit clk;
  logic [3:0] v = 4'b0101;

  clocking cb @(posedge clk);
    input #1step v;
  endclocking

  cover property (@(posedge clk) $past(cb.v) === 4'bxxxx)
    $display("holds");

  initial begin
    #5 clk = 1;
    #5;
  end
endmodule
