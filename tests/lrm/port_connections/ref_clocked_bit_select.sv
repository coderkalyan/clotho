// 23.3.3.2, 10.4.2, 4.6: a module assigns its ref port by a nonblocking assignment
// at a clock edge. Outside, one variable has a run-time bit assigned nonblocking
// and the other is assigned blocking. In a step with both, the module's assignment
// is executed last, as the edge follows the other, so its value remains.
module register(ref logic [7:0] q, input clk, input [7:0] d);
  always @(posedge clk) q <= d;
endmodule

module top;
  logic [7:0] a = 8'h00, b = 8'h00;
  logic [7:0] da = 8'h21, db = 8'h42;
  logic clk = 1'b0;
  int i;
  register c0(a, clk, da);
  register c1(b, clk, db);

  initial begin
    #1 i = 4;
    a[i] <= 1'b1;
    b = 8'h0f;
    #1 $display("written outside: ports %h %h outside %h %h", c0.q, c1.q, a, b);
    i = 1;
    a[i] <= 1'b1;
    b = 8'hf0;
    clk = 1'b1;
    #1 $display("written and clocked in one step: ports %h %h outside %h %h",
                c0.q, c1.q, a, b);
    clk = 1'b0;
    da = 8'h33;
    db = 8'h44;
    i = 7;
    a[i] <= 1'b1;
    #1 $display("bit written after the clock: ports %h %h outside %h %h",
                c0.q, c1.q, a, b);
    clk = 1'b1;
    #1 $display("clocked: ports %h %h outside %h %h", c0.q, c1.q, a, b);
  end
endmodule
