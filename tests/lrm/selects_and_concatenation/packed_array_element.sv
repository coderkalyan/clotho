// 7.4.4, 7.4.5: the first index of a packed array picks an element by the
// first dimension, and the next one a bit within that element.
module t;
  logic [0:3][7:0] p = 32'h1122_334C;
  int              i, j;
  initial begin
    $display("element %h", p[0]);
    $display("part %h", p[3][3:0]);
    i = 3;
    j = 2;
    $display("bit %b", p[i][j]);
    p[i] = 8'h55;
    $display("write %h", p);
  end
endmodule
