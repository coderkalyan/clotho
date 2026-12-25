// 21.3.4.3: $sscanf reads from an unpacked array of byte.
module top;
  integer code, a, b;
  byte src [0:4];
  initial begin
    src = "12 34";
    code = $sscanf(src, "%d %d", a, b);
    $display("%0d %0d %0d", code, a, b);
  end
endmodule
