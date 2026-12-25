module top;
  int d [];
  initial begin
    d = '{4, 5};
    d = {6, d, d};
    $display("%0d: %0d %0d %0d %0d %0d", d.size(), d[0], d[1], d[2], d[3], d[4]);
    $finish;
  end
endmodule
