// Ruling on 11.4.14.4 with 10.4.2: under <= a with range uses the value that the same stream gives its variable.
module top;
  byte n = 1;
  byte a [0:3] = '{default: 8'hFF};
  initial begin
    {>>{n, a with [0 +: n]}} <= 24'h021122;
    $display("before %h %h %h %h %h", n, a[0], a[1], a[2], a[3]);
    #1 $display("after %h %h %h %h %h", n, a[0], a[1], a[2], a[3]);
  end
endmodule
