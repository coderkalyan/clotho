module top;
  bit [1:0][3:0] a;
  initial begin
    a = 8'b1111_0101;
    $display("%h %h", a[1], a[0]);
    $display("%h", a + 3);
    a = a + 8'd11;
    $display("%h", a);
  end
endmodule
