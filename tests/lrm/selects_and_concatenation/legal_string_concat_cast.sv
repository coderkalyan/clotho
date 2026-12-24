// 6.16 (Table 6-9): an integral value joins a string concatenation through a
// cast to string.
module t;
  string s = "x";
  initial begin
    s = {s, string'(8'h41)};
    $display("%s", s);
  end
endmodule
