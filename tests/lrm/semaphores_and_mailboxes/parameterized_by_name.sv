// 15.4.9, G.4: the parameter follows the mechanism of parameterized classes and
// is named T.
module top;
  mailbox #(.T(string)) m = new;
  string sent = "named", s;

  initial begin
    m.put(sent);
    m.get(s);
    $display("%s", s);
  end
endmodule
