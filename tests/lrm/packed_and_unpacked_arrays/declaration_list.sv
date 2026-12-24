module top;
  bit [7:0][31:0] v7 [1:5][1:10], v8 [0:255];
  initial begin
    v7[5][10][7] = 32'hDEADBEEF;
    v8[255][7] = 32'h12345678;
    $display("%h %h", v7[5][10][7], v7[5][9][7]);
    $display("%h %h", v8[255][7], v8[5][7]);
  end
endmodule
