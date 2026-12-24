// 7.4.6: legal twin of illegal_add_unpacked_array.
module test;
  logic [1:0][3:0] a;
  logic [7:0] y;
  initial begin
    a[1] = 4'd1;
    a[0] = 4'd2;
    y = a + 8'd3;
    $display("%h", y);
  end
endmodule
