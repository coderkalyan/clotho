module top;
  parameter W = 3;
  logic [-1:-4] neg;
  logic [-2:1] cross_zero;
  logic [5:5] one;
  logic [103:100] high;
  logic [W-1:0] par;
  logic [-1:0][3:0] multi;
  int i;
  initial begin
    neg = 4'b0011;
    cross_zero = 4'b0011;
    one = 1'b1;
    high = 4'b0011;
    par = 3'b011;
    multi = 8'hA5;
    $write("neg ");
    for (i = -4; i <= -1; i++) $write("%b", neg[i]);
    $write("\ncross_zero ");
    for (i = -2; i <= 1; i++) $write("%b", cross_zero[i]);
    $write("\nhigh ");
    for (i = 100; i <= 103; i++) $write("%b", high[i]);
    i = 5;
    $display("\none %b %b", one, one[i]);
    $display("par %b", par);
    i = -1;
    $display("multi %h %h", multi[i], multi[0]);
  end
endmodule
