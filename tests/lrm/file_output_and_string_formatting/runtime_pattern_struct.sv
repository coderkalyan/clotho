// %p in a format known only at run time prints an unpacked structure. The white space
// is up to the implementation, so it is left out of what is printed here.
module runtime_pattern_struct;
  typedef struct {
    byte n;
    string name;
  } pair_t;
  pair_t p;
  string fmt, s;
  byte c;

  initial begin
    p.n = 10;
    p.name = "hi";
    fmt = "%p";
    $sformat(s, fmt, p);
    for (int i = 0; i < s.len(); i++) begin
      c = s[i];
      if (c > 32) $write("%c", c);
    end
    $write("\n");
  end
endmodule
