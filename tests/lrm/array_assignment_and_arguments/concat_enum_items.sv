module top;
  typedef enum int {RED = 3, GREEN = 5} color_t;
  color_t c [2];
  int a [2];
  initial begin
    c = '{GREEN, RED};
    a = {c};
    $display("%0d %0d", a[0], a[1]);
    $finish;
  end
endmodule
