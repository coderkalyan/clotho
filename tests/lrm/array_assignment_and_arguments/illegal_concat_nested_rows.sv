module top;
  typedef int row_t [$];
  int x;
  int y;
  row_t m [$];
  initial begin
    m = {{x, y}, {y}};
  end
endmodule
