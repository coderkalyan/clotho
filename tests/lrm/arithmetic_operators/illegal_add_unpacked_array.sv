// 7.4.6: an unpacked array cannot be treated as an integer in an expression.
module test;
  logic [3:0] a [2];
  logic [7:0] y;
  initial begin
    a[1] = 4'd1;
    a[0] = 4'd2;
    y = a + 8'd3;
    $display("%h", y);
  end
endmodule
