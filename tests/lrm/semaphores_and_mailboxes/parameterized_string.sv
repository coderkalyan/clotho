// 15.4.9: the example of the clause. A string literal is a message of type
// string in a mailbox of strings.
module top;
  typedef mailbox #(string) s_mbox;

  s_mbox sm = new;
  string s;

  initial begin
    sm.put("hello");
    sm.get(s);
    $display("%s", s);
  end
endmodule
