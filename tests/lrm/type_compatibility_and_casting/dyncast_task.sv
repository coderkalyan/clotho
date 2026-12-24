// $cast called as a task assigns a valid value.
module top;
  typedef enum {red, green, blue, yellow} colors_t;
  colors_t col;
  int i = 3;
  initial begin
    $cast(col, i);
    $display("col %0d", col);
  end
endmodule
