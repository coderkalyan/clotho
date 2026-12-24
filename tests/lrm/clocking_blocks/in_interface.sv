`timescale 1ns/1ns
// A clocking block in an interface is used through an interface port: its event, an input
// and an output, for two instances of the interface.
interface bus(input logic clk);
  int v;
  int o;

  clocking cb @(posedge clk);
    input v;
    output o;
  endclocking
endinterface

module user #(parameter int ID = 0) (bus b);
  initial begin
    @(b.cb) $display("user %0d at %0d: %0d", ID, $time, b.cb.v);
    b.cb.o <= ID + 100;
  end
endmodule

module top;
  bit clk1 = 0;
  bit clk2 = 0;

  bus b1(clk1);
  bus b2(clk2);
  user #(1) u1(b1);
  user #(2) u2(b2);

  initial begin
    b1.v = 11;
    b2.v = 22;
    #10 clk1 = 1; b1.v = 0;
    #10 clk2 = 1; b2.v = 0;
    #5 $display("o %0d %0d", b1.o, b2.o);
  end
endmodule
