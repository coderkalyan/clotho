// 4.9.3, 11.4.14.4: the index of a slice in a target is evaluated before anything is written. Only a `with` range is
// evaluated just before its array is unpacked.
module top;
  int i;
  byte a [4], d [];
  initial begin
    i = 0;
    {>>{i, a[i +: 2]}} = {32'd2, 16'h0708};
    $display("slice %0d: %0d %0d %0d %0d", i, a[0], a[1], a[2], a[3]);
    i = 0;
    a = '{0, 0, 0, 0};
    {>>{i, a with [i +: 2]}} = {32'd2, 16'h0708};
    $display("with %0d: %0d %0d %0d %0d", i, a[0], a[1], a[2], a[3]);
    i = 0;
    d = new [4];
    {>>{i, d[i +: 2]}} = {32'd2, 16'h0708};
    $display("dynamic %0d: %0d %0d %0d %0d", i, d[0], d[1], d[2], d[3]);
  end
endmodule
