// 6.16 (Table 6-9): a constant multiplier repeats a string variable too, and
// zero copies are the empty string, whatever the operands are.
module t;
  string s = "ab";
  string r;
  initial begin
    r = {2{s}};
    $display("two [%s] %0d", r, r.len());
    r = {0{"Hi"}};
    $display("zero [%s] %0d", r, r.len());
  end
endmodule
