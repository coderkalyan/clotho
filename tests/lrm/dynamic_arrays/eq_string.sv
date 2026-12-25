// 7.4.6, 11.2.2, 11.4.5: arrays of strings compare by the text of their elements, also a
// text built at run time, with both kinds of equality.
module test;
  string a[];
  string b[];
  string s;
  initial begin
    a = new[2];
    b = new[2];
    s = "a";
    a[0] = "ab";
    b[0] = {s, "b"};
    a[1] = "c";
    b[1] = "c";
    $display("same %b %b %b %b", a == b, a != b, a === b, a !== b);
    b[1] = "d";
    $display("text %b %b %b %b", a == b, a != b, a === b, a !== b);
    b[1] = "c";
    b = new[3](b);
    $display("size %b %b %b %b", a == b, a != b, a === b, a !== b);
  end
endmodule
