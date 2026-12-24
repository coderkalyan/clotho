// $past takes the current value of an automatic variable and of a const cast. The calls
// are made at the second tick only; the first tick counts all the same.
module top;
  bit clk, show;
  logic [1:0] b;
  int v = 1;

  always @(posedge clk) begin
    v = v + 10;
    if (show) begin
      for (int i = 0; i < 2; i++)
        $display("automatic index, b[%0d]: past=%b", i, $past(b[i]));
      $display("const cast: past=%0d", $past(const'(v)));
    end
  end

  initial begin
    b = 2'b10;
    #5 clk = 1;
    #5 clk = 0;
    show = 1;
    b = 2'b01;
    v = 3;
    #5 clk = 1;
    #5;
  end
endmodule
