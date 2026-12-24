// 25.2: processes and assignments of an interface run once per instance, not per port.
interface meter(input logic clk);
  int n = 0;
  wire [7:0] twice;
  assign twice = 2 * n;
  initial $display("started");
  always @(posedge clk) n = n + 1;
endinterface

module m(meter p);
  logic [7:0] got;
  assign got = p.twice;
endmodule

module top;
  logic clk = 0;
  meter i(clk);
  m a(.p(i));
  m b(.p(i));
  initial begin
    repeat (3) begin
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("%0d %0d %0d", i.n, a.got, b.got);
  end
endmodule
