// 23.3.3.5: the dimensions of a multidimensional array port correspond one by
// one, each from its own left index.
module child(input var int p[0:1][0:2]);
endmodule

module top;
  int a[1:0][0:2];
  int b[0:1][2:0];
  child outer(a);
  child inner(b);

  initial begin
    for (int i = 0; i < 2; i++)
      for (int j = 0; j < 3; j++) begin
        a[i][j] = 10 * i + j;
        b[i][j] = 10 * i + j;
      end
    #1 $display("outer reversed %0d %0d %0d %0d",
                outer.p[0][0], outer.p[0][2], outer.p[1][0], outer.p[1][2]);
    $display("inner reversed %0d %0d %0d %0d",
             inner.p[0][0], inner.p[0][2], inner.p[1][0], inner.p[1][2]);
  end
endmodule
