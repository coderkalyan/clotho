// 7.5, 7.6: a dynamic array takes the size and the elements of the pattern assigned to it.
module top;
  int d [];
  initial begin
    d = '{4, 5};
    $display("size=%0d: %0d %0d", d.size(), d[0], d[1]);
    d = '{6, 7, 8};
    $display("size=%0d: %0d %0d %0d", d.size(), d[0], d[1], d[2]);
  end
endmodule
