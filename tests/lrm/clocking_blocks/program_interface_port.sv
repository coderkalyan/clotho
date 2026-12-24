`timescale 1ns/1ns
// A clocking block in a program takes its clock and signals from an interface port with a
// modport.
interface bus_a(input logic clk);
  logic [15:0] data;
  logic write;
  modport test(input data, output write, input clk);
endinterface

program tb(bus_a.test a);
  clocking cd1 @(posedge a.clk);
    input data = a.data;
    output write = a.write;
  endclocking

  initial begin
    @(cd1) $display("data %0d", cd1.data);
    cd1.write <= 1;
    #5;
  end
endprogram

module top;
  bit clk = 0;

  bus_a b(clk);
  tb p(b);

  initial begin
    b.data = 1;
    b.write = 0;
    #10 b.data = 2; clk = 1;
    #2 $display("write %b", b.write);
  end
endmodule
