// 14.13, 25.9: a clocking block of the instance behind a handle samples the nets connected
// to that instance. `same` connects one net to both ports.
interface bus(input logic clk, inout wire a, inout wire b);
  clocking cb @(posedge clk);
    input a, b;
  endclocking
endinterface

module top;
  logic clk = 0;
  wire p = 1, q = 0;
  bus same(.clk(clk), .a(p), .b(p));
  bus split(.clk(clk), .a(p), .b(q));
  bus swapped(.clk(clk), .a(q), .b(p));
  virtual bus v;

  initial begin
    #5 clk = 1;
    #1;
    v = same;
    $display("%b %b", v.cb.a, v.cb.b);
    v = split;
    $display("%b %b", v.cb.a, v.cb.b);
    v = swapped;
    $display("%b %b", v.cb.a, v.cb.b);
  end
endmodule
