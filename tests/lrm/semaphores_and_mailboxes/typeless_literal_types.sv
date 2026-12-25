// 15.4.5, 15.4.6 with 5.7.1, 5.9 and 6.22.2: a typeless mailbox keeps the type of
// a literal. An integer literal is a vector of type logic, so it is not
// equivalent to int; a string literal is a packed array, not a string.
module top;
  mailbox a = new;
  mailbox b = new;
  mailbox c = new;
  int two_state, r;
  integer four_state;
  string s;

  initial begin
    a.put(5);
    r = a.try_get(two_state);
    $display("5 to int: %0d", r < 0);
    b.put(32'sd5);
    r = b.try_get(four_state);
    $display("32'sd5 to integer: %0d, %0d", r > 0, four_state);
    c.put("abc");
    r = c.try_get(s);
    $display("string literal to string: %0d", r < 0);
  end
endmodule
