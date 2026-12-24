// 23.3.3, 9.4.2: a value arriving through a port is a change of the port or of
// the signal outside, and wakes what waits on it, in every instance. Writing the
// same value again is no change. Changes at time 0 are not counted.
module net_sink(input wire [7:0] p);
  int n = 0;
  always @(p) if ($time > 0) n++;
endmodule

module var_sink(input var logic [7:0] p);
  int n = 0;
  always @(p) if ($time > 0) n++;
endmodule

module writer;
  initial begin
    #1 top.x = 8'h05;
    #1 top.x = 8'h05;
    #1 top.x <= 8'ha0;
  end
endmodule

module counter(input clk, output logic [7:0] q = 8'h00);
  always @(posedge clk) q <= q + 8'h01;
endmodule

module top;
  logic [7:0] x;
  writer w();
  net_sink n0(x), n1(x);
  var_sink v0(x), v1(x);

  logic clk = 1'b0;
  logic [7:0] a;
  wire [7:0] b, c;
  counter ca(clk, a);
  counter cb(clk, b);
  counter cc(clk, c);
  int posedges = 0, changes = 0;
  always @(posedge a[0]) posedges++;
  always @(b) if ($time > 0) changes++;

  initial begin
    #5 $display("input nets %0d %0d", n0.n, n1.n);
    $display("input variables %0d %0d", v0.n, v1.n);
    repeat (3) begin
      #1 clk = 1'b1;
      #1 clk = 1'b0;
    end
    #1 $display("posedges of a variable outside %0d", posedges);
    $display("changes of a net outside %0d", changes);
    $display("net without a waiter %0d", c);
  end
endmodule
