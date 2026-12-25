// A string may be an operand of the concatenation assigned to it.
module t;
  string s;
  initial begin
    s = "ab";
    s = {s, s};
    $display("[%s]", s);
    s = {"<", s, "-", s};
    $display("[%s]", s);
  end
endmodule
