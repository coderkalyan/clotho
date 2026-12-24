// 7.8.4: the index is evaluated as a cast to the index type, so an integer can index
// an array whose index type is an enum.
module top;
  typedef enum {RED, GREEN} color_t;
  int a[color_t];
  int i;
  initial begin
    a[1] = 7;
    $display("literal %0d", a[GREEN]);
    i = 0;
    a[i] = 8;
    $display("variable %0d", a[RED]);
  end
endmodule
