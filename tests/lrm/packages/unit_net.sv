// 3.12.1: the compilation-unit scope may hold a net, driven from any module.
wor [1:0] bus;

module drive_low;
  assign bus = 2'b01;
endmodule

module drive_high;
  assign $unit::bus = 2'b10;
endmodule

module top;
  drive_low u1();
  drive_high u2();
  initial #1 $display("bus %b", bus);
endmodule
