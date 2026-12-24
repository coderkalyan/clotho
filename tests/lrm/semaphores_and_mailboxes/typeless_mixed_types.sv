// 15.4.5, 15.4.9: one typeless mailbox can hold messages of different types.
module top;
  mailbox m = new;
  int i = 42, i2;
  string s = "text", s2;
  real r = 1.5, r2;

  initial begin
    m.put(i);
    m.put(s);
    m.put(r);
    m.get(i2);
    m.get(s2);
    m.get(r2);
    $display("%0d %s %0.2f", i2, s2, r2);
  end
endmodule
