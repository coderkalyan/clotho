// Before there is a past tick, $past still takes the current value of an automatic
// variable and of a const cast. The static parts of the expression have their default
// sampled value.
module top;
  bit clk;
  logic [1:0] b = 2'b10;
  int v = 1;
  int w = 1;

  always @(posedge clk) begin
    for (int i = 0; i < 2; i++)
      $display("automatic index, b[%0d]: past=%b", i, $past(b[i]));
    $display("const cast: past=%0d", $past(10 * w + const'(v)));
  end

  initial begin
    b = 2'b01;
    v = 3;
    w = 2;
    #5 clk = 1;
    #5;
  end
endmodule
