// 11.2.2: comparing arrays of strings compares the strings, not where they are
// stored.
module t;
  string a[2], b[2];
  string part = "a";
  initial begin
    a[0] = "ab";
    a[1] = "cd";
    b[0] = {part, "b"};
    b[1] = "cd";
    $display("equal: == %b != %b", a == b, a != b);
    b[0] = {part, "x"};
    $display("differ: == %b != %b", a == b, a != b);
  end
endmodule
