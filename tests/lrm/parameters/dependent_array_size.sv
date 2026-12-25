// 23.10.3: the size of an array parameter, and so its default, follow an override of another parameter.
module m #(int N = 2, int V [N] = '{default: 7});
  task show();
    $display("%0d %0d", $size(V), V[N-1]);
  endtask
endmodule
module top;
  m u0();
  m #(4) u1();
  m #(3, '{1, 2, 3}) u2();
  initial begin
    u0.show();
    u1.show();
    u2.show();
  end
endmodule
