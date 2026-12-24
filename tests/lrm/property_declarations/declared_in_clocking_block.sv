// 16.12: a property may be declared in a clocking block, whose event is then
// its clock (16.16). The assertion names no clock.
module top;
  bit clk;
  logic [3:0] v;
  int t;
  bit [0:3] fail;

  bit [0:3][3:0] at_pos = 16'h9339;
  bit [0:3][3:0] at_neg = 16'h3572;

  clocking cb @(negedge clk);
    property below(x);
      x < 4;
    endproperty
  endclocking

  a1: assert property (cb.below(v)) else fail[t] = 1;

  initial begin
    for (t = 0; t < 4; t++) begin
      v = at_pos[t];
      #5 clk = 1;
      #1 v = at_neg[t];
      #4 clk = 0;
      #5;
    end
    $display("fail %b", fail);
  end
endmodule
