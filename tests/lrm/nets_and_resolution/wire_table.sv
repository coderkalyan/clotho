// 6.6.1, Table 6-2. Each line: the two drivers, then a wire and a tri.
// The last four lines, x against 0 or 1, rest on a ruling: 28.12.3 b) read alone removes the
// equal level of the opposite value and gives 0 or 1, but Table 6-2 and 28.12.2 hold.
module top;
  logic a, b;
  wire w;
  tri t;
  assign w = a;
  assign w = b;
  assign t = a;
  assign t = b;
  task show(input logic p, input logic q);
    a = p;
    b = q;
    #1 $display("%b %b: %b %b", p, q, w, t);
  endtask
  initial begin
    show(1'b0, 1'b0);
    show(1'b0, 1'b1);
    show(1'b1, 1'b0);
    show(1'b1, 1'b1);
    show(1'b0, 1'bz);
    show(1'bz, 1'b0);
    show(1'b1, 1'bz);
    show(1'bz, 1'bz);
    show(1'bz, 1'b1);
    show(1'bx, 1'bx);
    show(1'bx, 1'bz);
    show(1'bz, 1'bx);
    show(1'b0, 1'bx);
    show(1'bx, 1'b0);
    show(1'b1, 1'bx);
    show(1'bx, 1'b1);
  end
endmodule
