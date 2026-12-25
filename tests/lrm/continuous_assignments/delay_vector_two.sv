// Ruling on 10.3.3 and 28.16: with two delays, a vector net turns off after the smaller one.
// A change to x still takes the rising delay.
module top;
  logic [1:0] a;
  wire [1:0] p, q;
  time t0, tp, tq;
  assign #(10, 4) p = a;
  assign #(4, 10) q = a;
  always @(p) tp = $time;
  always @(q) tq = $time;

  task change(input logic [1:0] v);
    t0 = $time;
    a = v;
    #20 $display("p=%b after %0d, q=%b after %0d", p, tp - t0, q, tq - t0);
  endtask

  initial begin
    a = 2'b11;
    #50;
    change(2'bzz);
    change(2'b11);
    change(2'b1x);
  end
endmodule
