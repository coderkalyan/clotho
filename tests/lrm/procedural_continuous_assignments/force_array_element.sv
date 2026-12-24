// 10.6.2, 6.4, 6.5: an element of a fixed-size unpacked array is a singular variable.
// Forcing it overrides writes to it, also those made through the whole array or a
// variable index, and leaves the other elements alone.
module top;
  logic [3:0] m [0:1] = '{4'd1, 4'd2};
  int i = 1;

  initial begin
    force m[1] = 4'd9;
    #1 $display("forced: %0d %0d", m[0], m[1]);
    m[0] = 4'd3;
    m[1] = 4'd4;
    #1 $display("elements written: %0d %0d", m[0], m[1]);
    m = '{4'd7, 4'd8};
    #1 $display("array written: %0d %0d", m[0], m[1]);
    m[i] = 4'd4;
    #1 $display("written by index: %0d %0d", m[0], m[1]);
    release m[1];
    m[1] = 4'd5;
    #1 $display("released and written: %0d %0d", m[0], m[1]);
  end
endmodule
