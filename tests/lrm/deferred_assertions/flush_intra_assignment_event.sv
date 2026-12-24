// 16.4.2, 9.4.5: an event control inside an assignment suspends the process as well, and
// resuming from it is a flush point.
module top;
  bit tick;
  int x;
  initial begin
    #1;
    a1: assert #0 (0) else $display("a1 report");
    tick <= 1;
    x = @(tick) 5;
    a2: assert #0 (0) else $display("a2 report: x=%0d", x);
    #1 $finish;
  end
endmodule
