// Without a default clocking no clock can be inferred in this procedure.
module top;
  bit clk;
  int v;

  always begin
    @(posedge clk);
    @(negedge clk);
    $display("%0d: past=%0d", $time, $past(v));
  end

  initial begin
    v = 1;
    #10 clk = 1;
    #10 clk = 0;
    #5;
  end
endmodule
