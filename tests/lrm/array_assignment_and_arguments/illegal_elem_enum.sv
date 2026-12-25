module top;
  typedef enum int {RED = 3, GREEN = 5} color_t;
  color_t c [2];
  int a [2];
  initial begin
    a = c;
  end
endmodule
