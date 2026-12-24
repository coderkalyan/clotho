module top;
  int d [];
  initial begin
    d = '{1, 2, 3, 4, 5};
    d[1:4] = d[0:3];
    $display("up %0d: %0d %0d %0d %0d %0d", d.size(), d[0], d[1], d[2], d[3], d[4]);
    d = '{1, 2, 3, 4, 5};
    d[0:3] = d[1:4];
    $display("down %0d: %0d %0d %0d %0d %0d", d.size(), d[0], d[1], d[2], d[3], d[4]);
    $finish;
  end
endmodule
