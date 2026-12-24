// 26.2, 26.5: a net declared in a package is one net, driven from any module, also by a wildcard name.
package p;
  wor [1:0] bus;
endpackage

module drive_low;
  import p::*;
  assign bus = 2'b01;
endmodule

module drive_high;
  assign p::bus = 2'b10;
endmodule

module top;
  drive_low u1();
  drive_high u2();
  initial #1 $display("bus %b", p::bus);
endmodule
