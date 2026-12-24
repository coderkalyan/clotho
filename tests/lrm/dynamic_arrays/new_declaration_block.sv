// 7.5.1, 6.21: new[] with a fixed-size source in the declaration of an automatic array
// inside a block of a static procedure.
module test;
  int b[2];
  initial begin
    b[1] = 6;
    begin
      automatic int e[] = new[3](b);
      $display("%0d: %0d %0d %0d", e.size(), e[0], e[1], e[2]);
    end
  end
endmodule
