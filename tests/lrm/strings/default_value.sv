// A string declared without an initial value is "", of length zero.
module t;
  string s;
  initial begin
    $display("len=%0d", s.len());
    $display("[%s]", s);
    $display("empty=%b", s == "");
  end
endmodule
