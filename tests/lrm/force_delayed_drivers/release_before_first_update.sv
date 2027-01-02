// The release comes before the assignment has delivered any value, so the
// variable returns to its default initial value until the first update.
module top;
  logic [7:0] v;
  assign #5 v = 8'h11;
  always @(v) $display("%0d v=%h", $time, v);
  bit [7:0] b;
  assign #20 b = 8'h11;
  always @(b) $display("%0d b=%h", $time, b);
  initial begin
    #2  force v = 8'hff;
    #1  release v;
    #3  force b = 8'hff;
    #1  release b;
    #20 $finish;
  end
endmodule
