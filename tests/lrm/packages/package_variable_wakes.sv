// 26.3, 9.2.2.2, 9.4.2, 10.3.2: a package variable written in one module wakes processes in others.
package p;
  logic clk = 0;
  logic [7:0] count = 0;
endpackage

module counter;
  always @(posedge p::clk) p::count <= p::count + 1;
endmodule

module watcher #(parameter int ID = 1);
  import p::*;
  wire [7:0] twice = count * 2;
  logic [7:0] plus, seen;
  int changes = 0;
  always_comb plus = count + 1;
  always @(count) changes++;
  always @(posedge clk) seen <= count;
  initial begin
    #(40 + ID);
    $display("%0d: continuous assignment %0d", ID, twice);
    $display("%0d: always_comb %0d", ID, plus);
    $display("%0d: change event %0d", ID, changes);
    $display("%0d: clock edge %0d", ID, seen);
  end
endmodule

module top;
  counter c();
  watcher #(1) w1();
  watcher #(2) w2();
  initial repeat (6) #5 p::clk = ~p::clk;
endmodule
