// Three delays on a scalar net: rise, fall, turn-off, and the smallest of them to x. The
// smallest is the fall delay of p and the turn-off delay of q.
module top;
  logic a;
  wire p, q;
  time t0, tp, tq;
  assign #(5, 3, 9) p = a;
  assign #(5, 9, 3) q = a;
  always @(p) tp = $time;
  always @(q) tq = $time;

  task change(input logic v);
    t0 = $time;
    a = v;
    #20 $display("p=%b after %0d, q=%b after %0d", p, tp - t0, q, tq - t0);
  endtask

  initial begin
    a = 1'b0;
    #50;
    change(1'b1);
    change(1'bx);
    change(1'b1);
    change(1'bz);
    change(1'b0);
    change(1'bz);
    change(1'bx);
    change(1'b0);
  end
endmodule
