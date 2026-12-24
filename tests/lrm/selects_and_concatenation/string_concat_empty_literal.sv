// 11.4.12.2, 6.16 (Table 6-9): beside a string operand a literal is converted
// to string first, so "" adds nothing rather than a zero byte.
module t;
  string s = "ab";
  string r;
  initial begin
    r = {s, "", s};
    $display("[%s] %0d", r, r.len());
  end
endmodule
