// 10.9, Syntax 10-5: the index key of an array pattern shall be a constant expression.
module top;
  int i = 1;
  int a [3];
  initial begin
    a = '{i:5, default:0};
    $display("%0d %0d %0d", a[0], a[1], a[2]);
  end
endmodule
