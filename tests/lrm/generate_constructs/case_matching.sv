// 27.5, 12.5: a case-generate matches as a case statement does: x and z exactly, all values
// extended to one width, signed only if all are signed, and the first match selected.
module top;
  case (2'b0x)
    2'b00: initial #1 $display("x: 00");
    2'b0x: initial #1 $display("x: 0x");
    default: initial #1 $display("x: default");
  endcase

  case (2'b0z)
    2'b01: initial #2 $display("z: 01");
    2'b0x: initial #2 $display("z: 0x");
    2'b0z: initial #2 $display("z: 0z");
    default: initial #2 $display("z: default");
  endcase

  case (2'b11)
    4'b1111: initial #3 $display("width: 1111");
    4'b0011: initial #3 $display("width: 0011");
    default: initial #3 $display("width: default");
  endcase

  case (2'sb11)
    4'sb0011: initial #4 $display("all signed: 0011");
    4'sb1111: initial #4 $display("all signed: 1111");
    default: initial #4 $display("all signed: default");
  endcase

  case (2'sb11)
    4'sb1111: initial #5 $display("one unsigned: 1111");
    4'b0011: initial #5 $display("one unsigned: 0011");
    default: initial #5 $display("one unsigned: default");
  endcase

  case (3)
    3: initial #6 $display("two matches: first");
    3: initial #6 $display("two matches: second");
  endcase
endmodule
