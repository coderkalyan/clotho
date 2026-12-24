// 6.6.5, 6.6.6, 6.7.1 b): the implied value reaches every element of an array of nets.
module top;
  tri1 a [3];
  tri0 [1:0] b [2][2];
  supply1 [1:0] s [2];
  initial begin
    #1;
    $display("tri1 %b %b", a[0], a[2]);
    $display("tri0 %b %b", b[0][0], b[1][1]);
    $display("supply1 %b %b", s[0], s[1]);
  end
endmodule
