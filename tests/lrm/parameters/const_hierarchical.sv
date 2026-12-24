// 6.20.6: a const may use a hierarchical name, with its value after elaboration, or another const.
module leaf;
  parameter int P = 1;
endmodule
module mid;
  leaf l();
endmodule
module top;
  mid m();
  const int c = m.l.P + 1;
  const int d = c * 2;
  defparam m.l.P = 6;
  initial begin
    $display("hierarchical %0d", c);
    $display("other const %0d", d);
  end
endmodule
