// LRM 9.4.2, 9.4.2.1, 15.5.1. The same for an edge list and for a named event.
module by_edge;
  logic clk = 0, rst = 0;
  logic [1:0] x;
  function void raise(); rst = 1; endfunction
  always @(posedge clk or posedge rst) x = {clk, rst};
  always @(posedge clk or posedge rst) raise();
  initial begin #1 rst = 1; #1 rst = 0; #1 clk = 1; end
endmodule

module by_trigger;
  int a, k, x;
  event ev;
  function void fire(); k = k + 1; -> ev; endfunction
  always @(a or ev) x = k;
  always @(a or ev) fire();
  initial #1 a = 1;
endmodule

module top;
  by_edge    u1();
  by_trigger u2();
  initial begin
    #4 $display("edge: %b", u1.x);
    $display("named event: %0d", u2.x);
  end
endmodule
