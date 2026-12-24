// 16.12: an instance behaves as the body written in its place, so a property
// without a clock takes the clock of each place it is used (16.13.3).
module top;
  bit clk;
  logic v;
  int t;
  bit [0:3] fail_pos, fail_neg;

  bit [0:3] at_pos = 4'b1011;
  bit [0:3] at_neg = 4'b0110;

  property holds;
    v;
  endproperty

  a1: assert property (@(posedge clk) holds) else fail_pos[t] = 1;
  a2: assert property (@(negedge clk) holds) else fail_neg[t] = 1;

  initial begin
    for (t = 0; t < 4; t++) begin
      v = at_pos[t];
      #5 clk = 1;
      #1 v = at_neg[t];
      #4 clk = 0;
      #5;
    end
    $display("posedge fail %b", fail_pos);
    $display("negedge fail %b", fail_neg);
  end
endmodule
