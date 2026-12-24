// 23.10: a defparam wins over the instance's own assignment, wherever it stands.
module leaf #(parameter int P = 1, Q = 2);
endmodule
module top;
  leaf #(5, 6) a();
  defparam a.P = 9;
  defparam b.P = 7;
  leaf #(.P(5)) b();
  initial begin
    $display("%0d %0d", a.P, a.Q);
    $display("%0d %0d", b.P, b.Q);
  end
endmodule
