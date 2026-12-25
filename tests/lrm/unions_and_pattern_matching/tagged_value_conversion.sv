module test;
  typedef union tagged packed { void None; int Num; } u_t;
  u_t u;
  bit [7:0] a = 8'd200;
  bit [7:0] b = 8'd100;
  byte c = -8'sd1;

  initial begin
    u = tagged Num (a + b);
    $display("sum %0d", u.Num);
    u = tagged Num c;
    $display("byte %0d", u.Num);
  end
endmodule
