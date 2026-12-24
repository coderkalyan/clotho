// 6.7.1, Syntax 6-2: an interconnect net can be declared with one delay.
module drv(output wire o);
  assign o = 1'b1;
endmodule

module rcv(input wire i);
  initial #100 $display("i=%b", i);
endmodule

module top;
  interconnect #1 w; drv d(w); rcv r(w);
  initial #200 $finish;
endmodule
