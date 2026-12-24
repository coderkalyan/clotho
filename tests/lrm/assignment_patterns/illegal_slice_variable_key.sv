// 10.9.1: an index key shall name an element of the target; for a slice at a variable position a
// constant key cannot.
module top;
  int a [0:3] = '{4{0}};
  int i = 1;
  initial begin
    a[i +: 2] = '{1:5, 2:6};
    $display("%0d %0d", a[1], a[2]);
  end
endmodule
