// %p escapes the characters of a string that would not be legal inside quotes.
// Which escape stands for a newline is left open, so only its absence as a
// plain character is checked.
module top;
  string quote = "a\"b";
  string slash = "a\\b";
  string line = "a\nb";
  string s;
  int plain = 0;
  initial begin
    $display("quote %p", quote);
    $display("backslash %p", slash);
    s = $sformatf("%p", line);
    for (int i = 0; i < s.len(); i++)
      if (s.substr(i, i) == "\n") plain++;
    $display("plain newlines %0d", plain);
  end
endmodule
