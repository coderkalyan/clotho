// Ruling on 9.4.2.2: @* includes a variable that a with range reads, even if the same stream also writes it.
module top;
  byte n = 0;
  byte a [0:3];
  logic [23:0] c;
  always @* {>>{n, a with [0 +: n]}} = c;
  initial begin
    #1 c = 24'h021122;
    #1 $display("source changed %h %h %h", n, a[0], a[1]);
    n = 1;
    #1 $display("n changed %h", n);
  end
endmodule
