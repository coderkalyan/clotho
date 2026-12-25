module top;
  localparam int P [2:0] = '{1, 2, 3};
  class holder_c;
    int p [] = P;
  endclass
  holder_c x;
  holder_c y;
  initial begin
    x = new;
    y = new;
    x.p[0] = 9;
    $display("x %0d: %0d %0d %0d", x.p.size(), x.p[0], x.p[1], x.p[2]);
    $display("y %0d: %0d %0d %0d", y.p.size(), y.p[0], y.p[1], y.p[2]);
    $finish;
  end
endmodule
