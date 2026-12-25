module top;
  typedef union {
    int i;
    bit [7:0] b;
  } num_t;
  num_t u [2];
  initial begin
    u[0].i = -5;
    u[1].b = 8'h3C;
    $display("%0d %h", u[0].i, u[1].b);
  end
endmodule
