`timescale 1ns/1ps

// How x and z travel through operators and statements: bitwise, reduction, logical,
// equality and case equality, relational, arithmetic, shifts, the conditional operator,
// if and case/casez/casex, and nets driven by several drivers.
module tb;
  logic [3:0] a, b, sel;
  logic       c;
  wire  [3:0] bus;
  logic [3:0] drv0, drv1;
  assign bus = drv0;
  assign bus = drv1;

  task automatic show(input string what, input logic [3:0] v);
    $display("%-14s %b", what, v);
  endtask

  initial begin
    a = 4'b10x1; b = 4'b1z01; c = 1'bx;
    show("a & b", a & b);
    show("a | b", a | b);
    show("a ^ b", a ^ b);
    show("~a", ~a);
    show("&a |a ^a", {1'b0, &a, |a, ^a});
    show("a && b", {3'b0, a && b});
    show("!c", {3'b0, !c});
    show("a == b", {3'b0, a == b});
    show("a === b", {3'b0, a === b});
    show("a != 4'b1001", {3'b0, a != 4'b1001});
    show("a < b", {3'b0, a < b});
    show("a + b", a + b);
    show("a - 1", a - 1);
    show("a << 1", a << 1);
    show("a >> c", a >> c);
    show("4'b0101 >>> 1", $signed(4'b0101) >>> 1);
    show("c ? a : b", c ? a : b);
    show("c ? 4'b1100 : 4'b1010", c ? 4'b1100 : 4'b1010);
    if (c) show("if (x)", 4'b1111); else show("if (x) else", 4'b0000);
    sel = 4'b1x0z;
    case (sel)
      4'b1000: show("case", 4'd1);
      4'b1x0z: show("case", 4'd2);
      default: show("case", 4'd3);
    endcase
    casez (sel)
      4'b1?00: show("casez", 4'd1);
      4'b1x0?: show("casez", 4'd2);
      default: show("casez", 4'd3);
    endcase
    casex (sel)
      4'b1000: show("casex", 4'd1);
      default: show("casex", 4'd3);
    endcase
    drv0 = 4'b01zz; drv1 = 4'bz10z;
    #1 show("bus", bus);
    drv1 = 4'b1111;
    #1 show("bus", bus);
    $finish;
  end
endmodule
