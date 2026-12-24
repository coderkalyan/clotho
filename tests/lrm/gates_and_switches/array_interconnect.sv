// 28.3.6: an interconnect as long as the array connects one bit to each instance, LSB on the right.
module source (output wire [3:0] o);
  assign o = 4'b0010;
endmodule

module sink (input wire i, output wire o);
  assign o = i;
endmodule

module top;
  interconnect [3:0] n;
  wire [3:0] o;
  source a (n);
  sink b [3:0] (n, o);
  initial #1 $display("%b", o);
endmodule
