// 6.16 (Table 6-9): a concatenation of literals only is converted to string
// where a string is expected, and the conversion drops zero bytes.
module t;
  string h = "H";
  string r;
  initial begin
    r = {"H", ""};
    $display("assigned [%s] %0d", r, r.len());
    $display("compared %b", {"H", ""} == h);
    r = {h, {"i", ""}, "!"};
    $display("nested [%s] %0d", r, r.len());
  end
endmodule
