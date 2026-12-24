// 16.6: a static variable of a procedural block may be referenced.
module top;
  bit clk;
  int n;

  initial begin : stim
    static bit v;
    for (n = 1; n <= 3; n++) begin
      v = (n == 2);
      #5 clk = 1;
      #5 clk = 0;
    end
  end

  cover property (@(posedge clk) stim.v) $display("match at tick %0d", n);
endmodule
