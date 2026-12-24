// 27.2: port declarations and specparams are legal in a module beside a generate block.
module m(a, y);
  input a;
  output y;
  specparam D = 3;
  if (1) begin : g
    buf b(y, a);
  end
  initial #10 $display("%b %0d", y, D);
endmodule

module top;
  wire y;
  m u(1'b1, y);
endmodule
