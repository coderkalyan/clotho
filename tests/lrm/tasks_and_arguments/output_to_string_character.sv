// 13.5, 6.16: a character of a string is a byte, and an output can be assigned to it, alone or in
// a concatenation. 6.16.2: a write outside the string changes nothing.
module t;
  string s = "abc";
  logic [7:0] v;
  task one(output byte o); o = "Z"; endtask
  task two(output logic [15:0] o); o = "XY"; endtask
  task increment(inout byte o); o = o + 1; endtask
  initial begin
    one(s[1]);
    $display("%s", s);
    increment(s[0]);
    $display("%s", s);
    one(s[9]);
    $display("%s", s);
    two({s[2], v});
    $display("%s %s", s, v);
  end
endmodule
