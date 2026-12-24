`timescale 1ns/1ns
// A default skew holds for each signal without its own; an override covers its own list
// only. A skew of #0 is a skew like any other, as the default and as an override.
module top;
  bit clk = 0;
  int a = 0, b = 0, c = 0, d = 0, e = 0, f = 0;

  clocking cb @(posedge clk);
    default input #4;
    input a;
    input #1step b;
    input #2 c, d;
    input #0 f;
    input e;
  endclocking

  clocking cz @(posedge clk);
    default input #0;
    input a;
    input #1step b;
  endclocking

  // Each variable holds the current time.
  initial repeat (10) #1 begin
    a++; b++; c++; d++; e++; f++;
  end

  initial begin
    #10 clk = 1;
    #1;
    $display("a %0d", cb.a);
    $display("b %0d", cb.b);
    $display("c %0d", cb.c);
    $display("d %0d", cb.d);
    $display("e %0d", cb.e);
    $display("f %0d", cb.f);
    $display("default zero: a %0d", cz.a);
    $display("default zero: b %0d", cz.b);
  end
endmodule
