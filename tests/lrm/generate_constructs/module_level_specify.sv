// 27.2: a specify block is legal in a module beside a generate block.
module m(input a, output y);
  specify
    (a => y) = 1;
  endspecify
  if (1) begin : g
    buf b(y, a);
  end
  initial #10 $display("%b", y);
endmodule

module top;
  wire y;
  m u(1'b1, y);
endmodule
