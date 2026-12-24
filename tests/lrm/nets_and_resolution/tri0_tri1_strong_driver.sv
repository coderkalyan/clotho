// Tables 6-5 and 6-6: strong drivers override the pull and are resolved with each other;
// the pull returns when both are z.
// The last four lines, x against 0 or 1, rest on a ruling: 28.12.3 b) read alone gives 0 or
// 1, but the tables and 28.12.2 hold.
module top;
  logic d, e;
  tri0 a;
  tri1 b;
  assign a = d;
  assign a = e;
  assign b = d;
  assign b = e;
  task show(input logic p, input logic q);
    d = p;
    e = q;
    #1 $display("%b %b: %v %v", p, q, a, b);
  endtask
  initial begin
    show(1'b1, 1'bz);
    show(1'b0, 1'bz);
    show(1'bx, 1'bz);
    show(1'b0, 1'b1);
    show(1'bz, 1'bz);
    show(1'b0, 1'bx);
    show(1'bx, 1'b0);
    show(1'b1, 1'bx);
    show(1'bx, 1'b1);
  end
endmodule
