// 24.3, 25.5: a program may have a generic interface port or a modport. Through
// it, the program waits on a design signal, reads the value the design wrote at
// that edge, and writes to the design.
interface bus;
  bit clk;
  int d = 3;
  int r = 0;
  modport tb (input clk, input d, output r);
endinterface

module top;
  bus i();
  p1 u1(i);
  p2 u2(i);
  always @(posedge i.clk) i.d <= i.d + 1;
  initial begin
    #5 i.clk = 1;
    #5 i.clk = 0;
    #5 i.clk = 1;
  end
endmodule

program p1(interface b);
  initial begin
    @(posedge b.clk);
    $display("generic read %0d", b.d);
    b.r = 8;
    $display("generic wrote %0d", top.i.r);
  end
endprogram

program p2(bus.tb b);
  initial begin
    repeat (2) @(posedge b.clk);
    $display("modport read %0d", b.d);
    b.r = 9;
    $display("modport wrote %0d", top.i.r);
  end
endprogram
