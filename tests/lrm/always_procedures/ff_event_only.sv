// 9.2.2.4: always_ff has no run at time zero and no implicit sensitivity; only
// its event control starts it.
module top;
  logic clk = 1;
  int d, q;

  always_ff @(posedge clk) begin
    q <= d;
    $display("run at %0d", $time);
  end

  initial begin
    #1 d = 5;
    #1 clk = 0;
    #1 clk = 1;
    #1 $display("q=%0d", q);
  end
endmodule
