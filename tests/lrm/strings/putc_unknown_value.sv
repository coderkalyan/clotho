// The second argument of putc is a byte, a 2-state type: x bits become 0.
module t;
  string s;
  logic [7:0] v;
  initial begin
    s = "Hi";
    v = 8'bxxxxxxxx;
    s.putc(0, v);
    $display("[%s] %0d", s, s.len());
    v = 8'b0100000x;
    s.putc(0, v);
    $display("[%s] %0d", s, s.len());
  end
endmodule
