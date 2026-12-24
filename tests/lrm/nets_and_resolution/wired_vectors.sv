// 6.6.3, 6.7.1: a driver of one bit of a wired vector takes no part in the other bits.
module top;
  wand [3:0] a;
  wor [3:0] o;
  assign a = 4'b1111;
  assign a[0] = 1'b0;
  assign o = 4'b0000;
  assign o[0] = 1'b1;
  initial begin
    #1;
    $display("wand %b", a);
    $display("wor %b", o);
  end
endmodule
