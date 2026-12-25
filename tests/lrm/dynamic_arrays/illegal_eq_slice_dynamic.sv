// 11.2.2, 7.4.5: a slice of a dynamic array is a fixed-size array, so its type is not
// equivalent to that of a dynamic array (ruling D7).
module test;
  int d[];
  int e[];
  int y;
  initial begin
    d = new[3];
    e = new[2];
    y = (d[0:1] == e);
    $display("%0d", y);
  end
endmodule
