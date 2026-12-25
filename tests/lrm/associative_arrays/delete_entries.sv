// 7.9.2, 7.9.3: exists() reports the entry, not its value, and allocates nothing.
// delete(index) removes one entry and silently ignores an absent one; delete without
// an index removes all.
module top;
  int words[string];
  initial begin
    words["hello"] = 0;
    words["sad"] = 2;
    words["world"] = 3;
    $display("exists %0d %0d", words.exists("hello"), words.exists("absent"));
    $display("num %0d", words.num());
    words.delete("sad");
    $display("one: num %0d exists %0d", words.num(), words.exists("sad"));
    words.delete("absent");
    $display("absent: num %0d", words.num());
    words.delete;
    $display("all: num %0d", words.num());
  end
endmodule
