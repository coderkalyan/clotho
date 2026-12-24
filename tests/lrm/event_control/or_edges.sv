// 9.4.2.1: an edge identifier applies to its own event of the list only.
module top;
  logic a = 0, b = 0, c = 0;

  always @(posedge a, negedge b or c) $display("event at %0d", $time);

  initial begin
    #1 a = 1;  // posedge a
    #1 a = 0;
    #1 b = 1;
    #1 b = 0;  // negedge b
    #1 c = 1;  // c changes
    #1 c = 0;  // c changes
  end
endmodule
