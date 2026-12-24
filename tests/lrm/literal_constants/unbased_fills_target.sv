// 5.7.1: an unbased unsized literal sets every bit of its target, wide or narrow.
module t;
  logic [67:0] v;
  logic [3:0] n;
  initial begin
    v = '1;
    $display("1 %h", v);
    v = '0;
    $display("0 %h", v);
    v = 'x;
    $display("x %h", v);
    v = 'z;
    $display("z %h", v);
    v = 'X;
    $display("X %h", v);
    v = 'Z;
    $display("Z %h", v);
    n = '1;
    $display("narrow 1 %b", n);
    n = '0;
    $display("narrow 0 %b", n);
    n = 'x;
    $display("narrow x %b", n);
    n = 'z;
    $display("narrow z %b", n);
  end
endmodule
