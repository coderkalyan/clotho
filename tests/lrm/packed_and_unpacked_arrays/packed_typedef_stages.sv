module top;
  typedef bit [1:5] bsix;
  bsix [1:10] v5;
  initial begin
    v5 = '0;
    v5[10][5] = 1'b1;
    v5[1][1] = 1'b1;
    v5[2] = 5'b10101;
    $display("%h", v5);
  end
endmodule
