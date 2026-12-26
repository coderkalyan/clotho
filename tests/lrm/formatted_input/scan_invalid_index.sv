// 21.3.4.3 with 7.4.5: storing a real number through an invalid index performs no
// operation, so every element keeps its value.
module scan_invalid_index;
  real a [0:3];
  int i;
  integer code;
  initial begin
    a = '{6.0, 7.0, 8.0, 9.0};
    i = 7;
    code = $sscanf("1.5", "%f", a[i]);
    $display("%f %f %f %f", a[0], a[1], a[2], a[3]);
  end
endmodule
