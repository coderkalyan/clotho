// 9.2.2.4: the ban is on blocking timing controls, not on blocking assignments.
module top;
  logic clk = 0;
  int d = 5;
  int tmp, q;

  always_ff @(posedge clk) begin
    tmp = d + 1;
    q <= tmp;
  end

  initial begin
    #1 clk = 1;
    #1 $display("q=%0d", q);
  end
endmodule
