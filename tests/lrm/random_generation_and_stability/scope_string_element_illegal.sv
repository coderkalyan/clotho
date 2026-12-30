// 18.12, 13.5.2: a character of a string is a part of it, not a variable.
module top;
  string s = "abc";
  int ok;
  initial begin
    ok = std::randomize(s[0]);
    $display("ok=%0d", ok);
  end
endmodule
