// 11.3.6: the value has the signedness of the left-hand side, not of the right-hand side.
module top;
  logic signed [7:0] s;
  logic [7:0] u;
  int i;
  initial begin
    i = (s = 8'hfe);
    $display("signed %0d", i);
    i = (u = -8'sd2);
    $display("unsigned %0d", i);
  end
endmodule
