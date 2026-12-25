// 7.12.2, Table 6-9: strings sort in lexicographic order; reverse() takes them as they are.
module top;
  string s[] = '{"b", "abc", "", "ab", "B", "ab"};
  string words[3] = '{"hello", "sad", "world"};
  function automatic void show(string label);
    $write("%s:", label);
    foreach (s[i]) $write(" [%s]", s[i]);
    $display;
  endfunction
  initial begin
    s.reverse();
    show("reverse");
    s.sort();
    show("sort");
    s.rsort();
    show("rsort");
    words.reverse();
    $display("fixed-size reverse: %s %s %s", words[0], words[1], words[2]);
  end
endmodule
