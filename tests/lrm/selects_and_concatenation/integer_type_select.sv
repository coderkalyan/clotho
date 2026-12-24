// 7.4.1, 7.4.5: a type with a predefined width n is selected from as a packed
// array [n-1:0]; setting the top bit of a byte makes it negative.
module t;
  int  n = 32'h1234_5678;
  byte b = 8'h00;
  initial begin
    $display("%h", n[31:24]);
    b[7] = 1'b1;
    $display("%0d", b);
  end
endmodule
