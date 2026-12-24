// Whole unpacked arrays connect element by element from left to right,
// whatever the indices.
module top;
  wire a [0:1];
  wire b [1:0];
  assign a[0] = 1'b1;
  assign a[1] = 1'b0;
  alias a = b;

  initial begin
    #1 $display("b[1]=%b b[0]=%b", b[1], b[0]);
    $finish;
  end
endmodule
