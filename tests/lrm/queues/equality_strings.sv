// 7.10, 11.4.5: queues of strings are compared string by string, not as the text
// they hold together.
module top;
  string a[$] = {"a", "bc"};
  string b[$] = {"a", "bc"};
  string c[$] = {"ab", "c"};

  initial begin
    $display("same %0d", a == b);
    $display("same text %0d", a == c);
  end
endmodule
