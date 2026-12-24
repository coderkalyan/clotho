// 9.4 and 9.4.2.2: @* before a statement that reads nothing has no event that
// could end the wait, so the statement does not execute.
module top;
  int y = 0;

  initial begin
    @* y = 1;
    $display("passed the event control at %0d", $time);
  end

  initial #5 $display("y=%0d", y);
endmodule
