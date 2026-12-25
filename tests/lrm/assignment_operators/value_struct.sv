// 11.3.6: an assignment to an unpacked structure yields the structure.
module top;
  typedef struct {
    int x;
    string s;
  } item_t;
  item_t a, b;
  initial begin
    b = (a = '{3, "hi"});
    $display("a=%0d,%s b=%0d,%s", a.x, a.s, b.x, b.s);
  end
endmodule
