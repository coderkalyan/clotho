// 4.4.2, 23.6: at a clock edge, a read through a path precedes every nonblocking update.
module leaf(input logic clk);
  int d = 1, q = 10;
  always @(posedge clk) q <= d;
endmodule

module top;
  logic clk = 0;
  int sa, sb;
  leaf a(clk);
  leaf b(clk);

  always @(posedge a.clk) begin
    sa <= a.q;
    a.d <= a.d + 1;
  end

  always @(posedge b.clk) begin
    sb <= b.q;
    b.d <= b.d + 1;
  end

  initial begin
    b.d = 20;
    repeat (6) #5 clk = ~clk;
    $display("a d=%0d q=%0d seen=%0d", a.d, a.q, sa);
    $display("b d=%0d q=%0d seen=%0d", b.d, b.q, sb);
  end
endmodule
