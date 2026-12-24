// A tick at which the assertion is disabled still counts for $past. v is n at tick n,
// and the attempt at tick 2 is disabled, so it runs no action.
module top;
  bit clk, rst;
  int v;
  int n = 1;

  assert property (@(posedge clk) disable iff (rst) $past(v) == n - 1)
    $display("tick %0d: holds", n);
    else $display("tick %0d: fails", n);

  initial begin
    repeat (3) begin
      v = n;
      rst = (n == 2);
      #5 clk = 1;
      #5 clk = 0;
      n = n + 1;
    end
  end
endmodule
