// 23.10.1, 23.10.2, 23.6: parameters of arrays of instances, set for all of them or for one element.
module leaf;
  parameter int P = 0;
endmodule
module holder;
  leaf l();
  defparam l.P = 8;
endmodule
module top;
  leaf #(.P(3)) a(), b[1:0]();
  leaf d[1:0]();
  defparam d[0].P = 7;
  holder h[1:0]();
  initial begin
    $display("instantiation %0d %0d %0d", a.P, b[0].P, b[1].P);
    $display("defparam on one element %0d %0d", d[0].P, d[1].P);
    $display("defparam inside each %0d %0d", h[0].l.P, h[1].l.P);
  end
endmodule
