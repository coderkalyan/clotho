module top;
  bit [1:0][2:0][3:0] b;
  int i, j, k;
  initial begin
    b = 24'hABCDEF;
    $display("one index %h %h", b[1], b[0]);
    i = 1;
    j = 2;
    $display("two indices %h %h", b[i][j], b[0][1]);
    k = 1;
    $display("three indices %b %b", b[i][j][k], b[0][1][0]);
    $display("slice %h", b[i][2:1]);
    b[i][0] = 4'h7;
    $display("after an element %h", b);
    b[0][j][k] = 1'b1;
    $display("after a bit %h", b);
    b[0] = 12'h123;
    $display("after a subarray %h", b);
  end
endmodule
