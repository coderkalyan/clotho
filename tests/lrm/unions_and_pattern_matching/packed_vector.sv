module test;
  typedef union packed { bit [1:0][7:0] b; bit [15:0] v; } u_t;
  u_t u;
  bit [15:0] sum;
  bit [23:0] joined;

  initial begin
    u = 16'h12ff;
    sum = u + 16'h0001;
    joined = {u, 8'hab};
    $display("bytes %h %h", u.b[1], u.b[0]);
    $display("sum %h joined %h equal %b", sum, joined, u == 16'h12ff);
  end
endmodule
