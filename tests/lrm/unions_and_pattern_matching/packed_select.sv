module test;
  typedef union packed { bit [0:15] up; bit [15:0] down; } u_t;
  u_t u;

  initial begin
    u.down = 16'ha002;
    $display("select %h %b %b", u[15:12], u[1], u[0]);
    $display("member up %b", u.up[0]);
    u[7:4] = 4'hc;
    $display("down %h", u.down);
  end
endmodule
