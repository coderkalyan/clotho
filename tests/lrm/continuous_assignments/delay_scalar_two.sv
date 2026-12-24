// Two delays on a scalar net: transitions to x and to z take the smaller one.
module top;
  logic a;
  wire p, q;
  time t0, tp, tq;
  assign #(6, 2) p = a;
  assign #(2, 6) q = a;
  always @(p) tp = $time;
  always @(q) tq = $time;

  task change(input logic v);
    t0 = $time;
    a = v;
    #20 $display("p=%b after %0d, q=%b after %0d", p, tp - t0, q, tq - t0);
  endtask

  initial begin
    a = 0;
    #50;
    change(1'b1);
    change(1'bx);
    change(1'b0);
    change(1'bz);
    change(1'b1);
  end
endmodule
