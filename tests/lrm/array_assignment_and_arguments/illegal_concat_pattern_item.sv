module top;
  int a3 [1:3];
  int a9 [1:9];
  initial begin
    a9 = {a3, '{4, 5, 6, 7, 8, 9}};
  end
endmodule
