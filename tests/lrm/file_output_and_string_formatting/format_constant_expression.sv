// The format can be a constant expression other than one literal: a concatenation of
// literals or a string parameter. Its format specifications count wherever they stand.
module format_constant_expression;
  localparam string P = "p=%0d%%";
  string s;

  initial begin
    $sformat(s, {"x", "%0d", "yz"}, 5);
    $display("[%s]", s);
    $sformat(s, {"pct=%%", " v=%0d"}, 3);
    $display("[%s]", s);
    $sformat(s, P, 4);
    $display("[%s]", s);
    s = $sformatf({"phase %s ", "to %s"}, "run", "main");
    $display("[%s]", s);
    s = $sformatf(P, 5);
    $display("[%s]", s);
  end
endmodule
