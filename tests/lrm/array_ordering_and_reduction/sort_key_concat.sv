// 7.12.2, 11.8.1: the key is compared by its own signedness; a concatenation is unsigned.
module top;
  typedef struct {
    byte blue;
    byte green;
  } pixel_t;
  pixel_t a[4] = '{'{1, 5}, '{-1, 0}, '{1, -2}, '{0, 7}};
  initial begin
    a.sort(x) with ({x.blue, x.green});
    foreach (a[i]) $display("blue %0d green %0d", a[i].blue, a[i].green);
  end
endmodule
