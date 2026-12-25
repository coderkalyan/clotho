// 7.12.2, Table 6-9: sort() and rsort() order a fixed-size array of strings, whose lowest
// index is not 0, without a with clause.
module top;
  string s[3:5] = '{"sad", "world", "hello"};
  initial begin
    s.sort();
    $display("sort: %s %s %s", s[3], s[4], s[5]);
    s.rsort();
    $display("rsort: %s %s %s", s[3], s[4], s[5]);
  end
endmodule
