// Values wider than 64 bits convert in both directions, 4-state types
// included.
module t;
  typedef logic [95:0] wide_t;
  logic [103:0] w;
  wide_t x;
  string s;
  initial begin
    w = "Hello, \0world";
    s = string'(w);
    $display("to string [%s] %0d", s, s.len());
    x = wide_t'(s);
    $display("to vector %b", x === "Hello, world");
  end
endmodule
