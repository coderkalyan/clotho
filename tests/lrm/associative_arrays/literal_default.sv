// 7.9.11: the LRM's literals. Reading a nonexistent element yields the default,
// without a warning; keys are ordered by index, and the default is not an entry.
module top;
  string words[int] = '{default: "hello"};
  integer tab[string] = '{"Peter": 20, "Paul": 22, "Mary": 23, default: -1};
  string s;
  initial begin
    $display("missing %s", words[3]);
    words[3] = "world";
    $display("written %s, missing %s, num %0d", words[3], words[4], words.num());
    $display("missing %0d", tab["John"]);
    $display("num %0d", tab.num());
    if (tab.first(s))
      do $display("%s %0d", s, tab[s]); while (tab.next(s));
  end
endmodule
