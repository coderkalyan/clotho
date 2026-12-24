// 11.5.1, 7.4.1: part-selects of a vector with negative bounds, constant and variable, read
// and write the bits at the declared addresses. The last read is of a vector whose bounds
// are positive and do not start at 0.
module t;
  logic [-1:-8] neg;
  logic [15:8]  mid;
  int           i;
  initial begin
    neg = 8'hA5;
    mid = 8'hA5;
    $display("constant %h %h %h", neg[-1:-4], neg[-6 +: 4], neg[-3 -: 4]);
    i = -5;
    $display("variable +: %h", neg[i +: 4]);
    i = -2;
    $display("variable -: %h", neg[i -: 4]);
    neg = 8'h00;
    neg[-3:-6] = 4'hC;
    $display("write constant %h", neg);
    neg[-8 +: 2] = 2'b11;
    $display("write constant +: %h", neg);
    neg = 8'h00;
    i = -5;
    neg[i +: 3] = 3'b101;
    $display("write variable +: %h", neg);
    i = -6;
    neg[i -: 3] = 3'b111;
    $display("write variable -: %h", neg);
    i = 10;
    $write("offset %h", mid[i +: 4]);
    i = 13;
    $display(" %h", mid[i -: 4]);
  end
endmodule
