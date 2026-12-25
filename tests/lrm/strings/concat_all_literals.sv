// A concatenation of literals only is integral; it is converted to string
// when it is used as one.
module t;
  bit [15:0] r;
  string s;
  initial begin
    r = {"H", ""};
    $display("integral=%h", r);
    s = {"H", ""};
    $display("[%s] %0d", s, s.len());
    s = "ab";
    $display("equal=%b", s == {"a", "", "b"});
  end
endmodule
