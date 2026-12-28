// 11.4.14.4: the range of an unpack selects elements of its array, so a constant negative
// start is illegal.
module top;
  localparam int M = -1;
  byte d[];
  initial begin
    d = '{1, 2, 3};
    {>>{d with [M +: 2]}} = 16'h1122;
  end
endmodule
